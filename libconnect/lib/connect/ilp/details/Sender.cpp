#include "connect/ilp/details/Sender.h"

#include <algorithm>
#include <array>
#include <cstdint>

#include <boost/asio/post.hpp>

#include <openssl/base64.h>

#include "connect/https/HttpsConnection.h"
#include "connect/https/error/HttpsError.h"
#include "connect/https/message/HttpMethod.h"
#include "connect/https/message/HttpsRequest.h"
#include "connect/ilp/details/ServerReplies.h"

namespace scoof::ilp::detail {
    namespace asio = boost::asio;

    namespace {
        // Where QuestDB takes lines, their designated timestamps in nanoseconds, as IlpBuffer
        // writes them; and where it says what it takes.
        constexpr std::string_view WRITE_TARGET = "/write?precision=n";
        constexpr std::string_view SETTINGS_TARGET = "/settings";

        // The statuses of a server that may answer otherwise if asked again, as QuestDB's own
        // clients take them: unavailable, overloaded, out of space, timed out.
        [[nodiscard]]
        bool retriable_status(const unsigned status) noexcept {
            constexpr std::array<unsigned, 9> RETRIABLE{500, 503, 504, 507, 509, 523, 524, 529, 599};
            return std::ranges::contains(RETRIABLE, status);
        }

        [[nodiscard]]
        std::string base64(const std::string_view text) {
            std::size_t size = 0;
            static_cast<void>(EVP_EncodedLength(&size, text.size())); // false only past SIZE_MAX
            std::string encoded(size, '\0');
            const auto written = EVP_EncodeBlock(reinterpret_cast<std::uint8_t*>(encoded.data()),
                                                 reinterpret_cast<const std::uint8_t*>(text.data()), text.size());
            encoded.resize(written); // without the terminating null EVP_EncodedLength counts
            return encoded;
        }

        [[nodiscard]]
        std::string authorization_of(const IlpOptions& options) {
            if (!options.token.empty()) {
                return "Bearer " + options.token;
            }
            if (!options.username.empty()) {
                return "Basic " + base64(options.username + ":" + options.password);
            }
            return {};
        }

        // A request that got no answer: whether it may get one if sent again.
        [[nodiscard]]
        std::pair<IlpFailure, bool> transport_failure(const https::HttpsFailure& failure) {
            IlpFailure lost{.error = errc::unreachable, .cause = failure.error, .message = failure.cause.message()};
            if (failure.error == https::errc::protocol_error || failure.error == https::errc::response_too_large) {
                lost.error = errc::protocol_error;
                return {std::move(lost), false};
            }
            // A certificate refused is refused again; the rest is of a network or a server that
            // may come back.
            return {std::move(lost), failure.error != https::errc::tls_failed};
        }

        // A request answered with an error status, and whether it may be answered otherwise.
        [[nodiscard]]
        std::pair<IlpFailure, bool> status_failure(const https::HttpsResponse& response) {
            IlpFailure lost{.status = response.status};
            const auto type = response.header("Content-Type");
            const bool json = type && type->starts_with("application/json");
            read_error(response.body, json, lost);
            if (response.status == 401 || response.status == 403) {
                lost.error = errc::unauthorized;
            } else if (response.status == 404) {
                lost.error = errc::not_ilp;
            } else if (response.status >= 500) {
                lost.error = errc::server_error;
            } else {
                lost.error = errc::rejected;
            }
            return {std::move(lost), retriable_status(response.status)};
        }
    }

    Sender::Sender(io::detail::ContextImpl& context, https::HttpsClient http, IlpOptions options):
        _context(context),
        _io(context.io),
        _http(std::move(http)),
        _options(std::move(options)),
        _authorization(authorization_of(_options)),
        _retry_timer(_io) {}

    void Sender::on_loop(std::move_only_function<void(Sender&)> work) {
        if (_io.get_executor().running_in_this_thread()) {
            return work(*this);
        }
        asio::post(_io, [self = shared_from_this(), work = std::move(work)]() mutable {
            if (!self->_abandoned) {
                work(*self);
            }
        });
    }

    std::expected<void, std::error_code> Sender::send(IlpBuffer buffer) {
        if (_closed.load(std::memory_order_relaxed)) {
            return std::unexpected(make_error_code(errc::closed));
        }
        if (buffer.version() != _options.version) {
            return std::unexpected(make_error_code(errc::wrong_version));
        }
        if (buffer.empty()) {
            return {};
        }

        // Checked here, on the thread that sends, so that what waits for the loop counts too.
        // Threads sending at once may each take the last room, and go a buffer each past it.
        const auto size = buffer.size();
        if (_pending_bytes.load(std::memory_order_relaxed) >= _options.max_pending_bytes) {
            _rows_dropped.fetch_add(buffer.rows(), std::memory_order_relaxed);
            return std::unexpected(make_error_code(errc::queue_full));
        }
        _pending_bytes.fetch_add(size, std::memory_order_relaxed);

        const auto rows = buffer.rows();
        on_loop([bytes = buffer.release(), rows](Sender& self) mutable {
            self.enqueue(std::move(bytes), rows);
        });
        return {};
    }

    void Sender::enqueue(std::string bytes, const std::size_t rows) {
        if (_closed.load(std::memory_order_relaxed)) {
            // Closed while it was on its way to the loop.
            _pending_bytes.fetch_sub(bytes.size(), std::memory_order_relaxed);
            _rows_dropped.fetch_add(rows, std::memory_order_relaxed);
            return;
        }
        _queue.push_back({.bytes = std::move(bytes), .rows = rows, .seq = ++_enqueued_seq});
        next();
    }

    void Sender::flush(std::move_only_function<void()> done) {
        on_loop([done = std::move(done)](Sender& self) mutable {
            if (self._done_seq >= self._enqueued_seq) {
                // Posted, so that `done` never runs inside flush().
                asio::post(self._io, [weak = self.weak_from_this(), done = std::move(done)]() mutable {
                    if (const auto alive = weak.lock(); alive && !alive->_abandoned) {
                        done();
                    }
                });
                return;
            }
            self._flushes.emplace_back(self._enqueued_seq, std::move(done));
        });
    }

    void Sender::close() {
        _closed.store(true, std::memory_order_relaxed);
        on_loop([](Sender& self) {
            self.drop_everything();
        });
    }

    void Sender::drop_everything() {
        _retry_timer.cancel();
        if (_retry_waiting && _batch) {
            // The retry waiting is cancelled, and its handler sees the batch gone.
            _retry_waiting = false;
            _rows_dropped.fetch_add(_batch->rows, std::memory_order_relaxed);
            _pending_bytes.fetch_sub(_batch->body.size(), std::memory_order_relaxed);
            _done_seq = std::max(_done_seq, _batch->last_seq);
            _batch.reset();
        }
        for (const auto& waiting: _queue) {
            _rows_dropped.fetch_add(waiting.rows, std::memory_order_relaxed);
            _pending_bytes.fetch_sub(waiting.bytes.size(), std::memory_order_relaxed);
            _done_seq = waiting.seq;
        }
        _queue.clear();
        // The batch on its way, if any, is aborted: its handler drops it.
        if (_http) {
            _http->close();
        }

        auto flushes = std::move(_flushes);
        _flushes.clear();
        for (auto& [seq, done]: flushes) {
            done();
        }
    }

    void Sender::next() {
        if (_batch || _queue.empty() || _closed.load(std::memory_order_relaxed)) {
            return;
        }

        Batch batch{.first_try = Clock::now(), .backoff = _options.first_backoff};
        batch.body = std::move(_queue.front().bytes);
        batch.rows = _queue.front().rows;
        batch.last_seq = _queue.front().seq;
        _queue.pop_front();
        _batch = std::move(batch);
        top_up();
        attempt();
    }

    void Sender::top_up() {
        while (!_queue.empty() && _batch->body.size() + _queue.front().bytes.size() <= _options.max_request_bytes) {
            _batch->body += _queue.front().bytes;
            _batch->rows += _queue.front().rows;
            _batch->last_seq = _queue.front().seq;
            _queue.pop_front();
        }
    }

    std::vector<https::HttpsHeader> Sender::headers() const {
        std::vector<https::HttpsHeader> headers;
        if (!_authorization.empty()) {
            headers.push_back({"Authorization", _authorization});
        }
        return headers;
    }

    void Sender::attempt() {
        if (_settings == Settings::unknown) {
            _settings = Settings::fetching;
            _http->request({.target = std::string(SETTINGS_TARGET), .headers = headers()},
                           [weak = weak_from_this()](https::HttpsResult result, https::HttpsConnection) {
                               if (const auto self = weak.lock()) {
                                   self->on_settings(std::move(result));
                               }
                           });
            return;
        }
        if (!_version_taken) {
            // Posted, so that a queue of batches the server cannot take is not lost in one call.
            asio::post(_io, [weak = weak_from_this()] {
                if (const auto self = weak.lock(); self && !self->_abandoned && self->_batch) {
                    self->fail({.error = errc::version_unsupported});
                }
            });
            return;
        }

        if (!_batch->written) {
            // What came while the settings were asked for goes too.
            top_up();
            _batch->written = true;
        }
        auto request_headers = headers();
        request_headers.push_back({"Content-Type", "text/plain; charset=utf-8"});
        _http->request({.method = https::HttpMethod::post, .target = std::string(WRITE_TARGET), .headers = std::move(request_headers), .body = _batch->body},
                       [weak = weak_from_this()](https::HttpsResult result, https::HttpsConnection) {
                           if (const auto self = weak.lock()) {
                               self->on_written(std::move(result));
                           }
                       });
    }

    void Sender::on_settings(https::HttpsResult result) {
        _settings = Settings::unknown;
        if (!_batch) {
            return;
        }
        if (_closed.load(std::memory_order_relaxed)) {
            _rows_dropped.fetch_add(_batch->rows, std::memory_order_relaxed);
            return complete();
        }
        if (!result) {
            auto [failure, retriable] = transport_failure(result.error());
            return retry_or_fail(std::move(failure), retriable);
        }

        if (result->status == 404) {
            // A server older than /settings takes the first version alone.
            _settings = Settings::known;
            _version_taken = _options.version == IlpVersion::v1;
            return attempt();
        }
        if (result->status / 100 != 2) {
            auto [failure, retriable] = status_failure(*result);
            if (failure.error == errc::not_ilp) {
                failure.error = errc::server_error;
            }
            return retry_or_fail(std::move(failure), retriable);
        }

        const auto versions = taken_versions(result->body);
        if (!versions) {
            return retry_or_fail({.error = errc::protocol_error, .status = result->status, .message = "unreadable /settings"}, false);
        }
        _settings = Settings::known;
        _version_taken = std::ranges::contains(*versions, static_cast<int>(_options.version));
        attempt();
    }

    void Sender::on_written(https::HttpsResult result) {
        if (!_batch) {
            return;
        }
        if (_closed.load(std::memory_order_relaxed)) {
            // Aborted by close(), or answered as it went: either way, it is not told of.
            if (result && result->status / 100 == 2) {
                return succeed();
            }
            _rows_dropped.fetch_add(_batch->rows, std::memory_order_relaxed);
            return complete();
        }
        if (!result) {
            auto [failure, retriable] = transport_failure(result.error());
            return retry_or_fail(std::move(failure), retriable);
        }
        if (result->status / 100 == 2) {
            return succeed();
        }
        auto [failure, retriable] = status_failure(*result);
        retry_or_fail(std::move(failure), retriable);
    }

    void Sender::retry_or_fail(IlpFailure failure, const bool retriable) {
        const auto backoff = _batch->backoff;
        if (!retriable || Clock::now() + backoff - _batch->first_try > _options.retry_timeout) {
            return fail(std::move(failure));
        }

        _retries.fetch_add(1, std::memory_order_relaxed);
        _batch->backoff = std::min(backoff * 2, _options.max_backoff);
        _retry_waiting = true;
        _retry_timer.expires_after(backoff);
        _retry_timer.async_wait([weak = weak_from_this()](const boost::system::error_code ec) {
            const auto self = weak.lock();
            if (ec || !self || !self->_retry_waiting) {
                return;
            }
            self->_retry_waiting = false;
            self->attempt();
        });
    }

    void Sender::fail(IlpFailure failure) {
        failure.rows = _batch->rows;
        _rows_failed.fetch_add(_batch->rows, std::memory_order_relaxed);
        if (_options.on_failure) {
            _options.on_failure(failure);
        }
        if (_abandoned || !_batch) {
            return; // the handler destroyed the client, or closed it
        }
        complete();
    }

    void Sender::succeed() {
        _rows_sent.fetch_add(_batch->rows, std::memory_order_relaxed);
        _bytes_sent.fetch_add(_batch->body.size(), std::memory_order_relaxed);
        _requests_sent.fetch_add(1, std::memory_order_relaxed);
        complete();
    }

    void Sender::complete() {
        _pending_bytes.fetch_sub(_batch->body.size(), std::memory_order_relaxed);
        _done_seq = std::max(_done_seq, _batch->last_seq);
        _batch.reset();

        while (!_flushes.empty() && _flushes.front().first <= _done_seq) {
            auto done = std::move(_flushes.front().second);
            _flushes.pop_front();
            done();
            if (_abandoned) {
                return;
            }
        }
        next();
    }

    IlpStats Sender::stats() const noexcept {
        return {
            .rows_sent = _rows_sent.load(std::memory_order_relaxed),
            .bytes_sent = _bytes_sent.load(std::memory_order_relaxed),
            .requests_sent = _requests_sent.load(std::memory_order_relaxed),
            .rows_dropped = _rows_dropped.load(std::memory_order_relaxed),
            .rows_failed = _rows_failed.load(std::memory_order_relaxed),
            .retries = _retries.load(std::memory_order_relaxed),
        };
    }

    void Sender::abandon() {
        _abandoned = true;
        _closed.store(true, std::memory_order_relaxed);
        _retry_timer.cancel();
        _retry_waiting = false;
        _queue.clear();
        _flushes.clear();
        _batch.reset();
        _http.reset();
    }
}
