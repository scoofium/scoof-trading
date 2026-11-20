#include "quest/sink/QuestSink.h"

#include <condition_variable>
#include <mutex>
#include <utility>

#include "connect/https/HttpsClient.h"
#include "connect/ilp/IlpAuthorization.h"
#include "connect/ilp/error/IlpErrc.h"
#include "quest/sink/details/SendingLoop.h"

namespace scoof::quest {
    std::expected<std::unique_ptr<QuestSink>, std::error_code> QuestSink::create(const io::IOContext& home, const ilp::IlpEndpoint& endpoint, const ilp::IlpOptions& options,
                                                                                 output::Reporter& reporter, QuestSinkConfig config) {
        auto loop = std::make_unique<details::SendingLoop>();
        auto failures = std::make_unique<IlpFailures>();
        ilp::IlpOptions sending = options;
        sending.on_failure = [failures = failures.get()](const ilp::IlpFailure& failure) { failures->add(failure); };
        auto client = ilp::IlpClient::create(loop->context(), endpoint, std::move(sending));
        if (!client) {
            return std::unexpected(client.error());
        }
        auto exec = https::HttpsClient::create(home, {.host = endpoint.host, .port = endpoint.port},
                                               {.tls = options.tls, .connect_timeout = options.connect_timeout, .request_timeout = options.request_timeout,
                                                .ca_certificates = options.ca_certificates});
        if (!exec) {
            return std::unexpected(exec.error());
        }
        return std::unique_ptr<QuestSink>(new QuestSink(home, std::move(loop), std::move(failures), std::move(*client), std::move(*exec), ilp::ilp_authorization(options),
                                                        reporter, std::move(config)));
    }

    QuestSink::QuestSink(const io::IOContext& home, std::unique_ptr<details::SendingLoop> loop, std::unique_ptr<IlpFailures> failures, ilp::IlpClient client,
                         https::HttpsClient exec, std::string authorization, output::Reporter& reporter, QuestSinkConfig config):
        _home(home),
        _loop(std::move(loop)),
        _failures(std::move(failures)),
        _client(std::move(client)),
        _exec(std::move(exec)),
        _authorization(std::move(authorization)),
        _reporter(reporter),
        _config(std::move(config)),
        _buffer(_client->buffer()),
        _book_rows(_config.book_depth) {
        schedule_flush();
    }

    QuestSink::~QuestSink() {
        close();
    }

    std::string QuestSink::table(const std::string_view name) const {
        return _config.table_prefix + std::string(name);
    }

    void QuestSink::make_tables(std::vector<std::string> statements) {
        if (!_exec) {
            return; // made already
        }
        _setup = std::make_unique<TableSetup>(_home, std::move(*_exec), _authorization, std::move(statements), _reporter, _config.setup_retry, [this] {
            _ready = true;
            flush();
        });
        _exec.reset();
    }

    void QuestSink::wrote() {
        ++_stats.rows_written;
        if (_buffer.size() >= _config.max_buffer_bytes) {
            flush();
        }
    }

    void QuestSink::refused(const QuestError& error) {
        ++_stats.rows_refused;
        if (!_refusal_told) {
            _refusal_told = true;
            _reporter.error("questdb: a line refused, and others like it counted: {}: {}", to_string(error.errc), error.detail);
        }
    }

    void QuestSink::write_book(const std::string_view table, const OrderBookDeltas& deltas) {
        if (_config.book_depth == 0) {
            return;
        }
        const auto written = _book_rows.write(_buffer, table, deltas);
        if (!written) {
            if (written.error().errc == QuestErrc::book_refused) {
                ++_stats.books_refused;
                _book_rows.forget(deltas.instrument_id());
                return;
            }
            return refused(written.error());
        }
        if (*written) {
            wrote();
        }
    }

    void QuestSink::flush() {
        report_failures();
        if (_buffer.empty() || !_client) {
            return;
        }
        if (!_ready) {
            if (_buffer.size() >= _config.max_buffer_bytes) {
                _stats.rows_dropped += _buffer.rows();
                _buffer.clear();
                if (!_unready_told) {
                    _unready_told = true;
                    _reporter.error("questdb: the tables are not made yet; dropping lines meanwhile");
                }
            }
            return;
        }

        const auto rows = _buffer.rows();
        const auto sent = _client->send(std::exchange(_buffer, _client->buffer()));
        if (sent) {
            if (_dropping) {
                _dropping = false;
                _reporter.info("questdb: sending again");
            }
            return;
        }
        if (sent.error() == ilp::errc::queue_full) {
            _stats.rows_dropped += rows;
            if (!_dropping) {
                _dropping = true;
                _reporter.error("questdb: too much waiting to be sent; dropping lines until it goes");
            }
        }
        // Closed: nothing more goes.
    }

    bool QuestSink::flush_and_wait(const std::chrono::milliseconds wait) {
        flush();
        if (!_client) {
            return false;
        }
        // Shared with the flush's callback, on the sending loop's thread, which may come after
        // the wait is given up on.
        struct Waiting final {
            std::mutex mutex;
            std::condition_variable done_cv;
            bool done = false;
        };
        const auto waiting = std::make_shared<Waiting>();
        _client->flush([waiting] {
            const std::scoped_lock lock(waiting->mutex);
            waiting->done = true;
            waiting->done_cv.notify_one();
        });
        std::unique_lock lock(waiting->mutex);
        const bool done = waiting->done_cv.wait_for(lock, wait, [&] { return waiting->done; });
        lock.unlock();
        report_failures();
        return done;
    }

    void QuestSink::close() {
        if (!_client) {
            return;
        }
        _flush_timer.cancel();
        _setup.reset();
        if (_ready && !flush_and_wait(_config.close_wait)) {
            _reporter.error("questdb: stopped before all that was written went");
        } else if (!_ready && !_buffer.empty()) {
            _reporter.error("questdb: stopped before the tables were made; {} lines not written", _buffer.rows());
        }
        _client->close();
        _loop->stop();
        _client.reset(); // with no thread running its loop
    }

    ilp::IlpStats QuestSink::client_stats() const noexcept {
        return _client ? _client->stats() : ilp::IlpStats{};
    }

    void QuestSink::report_failures() {
        if (auto failed = _failures->take()) {
            const auto& [failure, count] = *failed;
            if (!_failing) {
                _failing = true;
                _sent_when_failing = client_stats().rows_sent;
                const auto detail = failure.message.empty() ? failure.cause.message() : failure.message;
                _reporter.error("questdb: {} batch(es) of lines lost, {}: {}", count, failure.error.message(), detail);
            }
            return;
        }
        if (_failing && client_stats().rows_sent > _sent_when_failing) {
            _failing = false;
            _reporter.info("questdb: lines taken again");
        }
    }

    void QuestSink::schedule_flush() {
        if (_config.flush_every.count() <= 0) {
            return;
        }
        _flush_timer = _home.after(_config.flush_every, [this] {
            flush();
            schedule_flush();
        });
    }
}
