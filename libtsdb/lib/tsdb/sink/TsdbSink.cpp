#include "tsdb/sink/TsdbSink.h"

#include <condition_variable>
#include <mutex>
#include <utility>

#include "connect/ilp/error/IlpErrc.h"
#include "tsdb/sink/details/SendingLoop.h"

namespace scoof::tsdb {
    std::expected<std::unique_ptr<TsdbSink>, std::error_code> TsdbSink::create(const io::IOContext& home, const TsdbBackend& backend, const ilp::IlpEndpoint& endpoint,
                                                                               const ilp::IlpOptions& options, output::Reporter& reporter, TsdbSinkConfig config) {
        auto loop = std::make_unique<details::SendingLoop>();
        auto failures = std::make_unique<IlpFailures>();
        ilp::IlpOptions sending = backend.ilp_options(options);
        auto maker = backend.table_maker(home, endpoint, sending);
        if (!maker) {
            return std::unexpected(maker.error());
        }
        sending.on_failure = [failures = failures.get()](const ilp::IlpFailure& failure) { failures->add(failure); };
        auto client = ilp::IlpClient::create(loop->context(), endpoint, std::move(sending));
        if (!client) {
            return std::unexpected(client.error());
        }
        return std::unique_ptr<TsdbSink>(
            new TsdbSink(home, std::move(loop), std::move(failures), std::move(*client), std::move(*maker), reporter, std::move(config)));
    }

    TsdbSink::TsdbSink(const io::IOContext& home, std::unique_ptr<details::SendingLoop> loop, std::unique_ptr<IlpFailures> failures, ilp::IlpClient client,
                       std::unique_ptr<TableMaker> maker, output::Reporter& reporter, TsdbSinkConfig config):
        _home(home),
        _loop(std::move(loop)),
        _failures(std::move(failures)),
        _client(std::move(client)),
        _maker(std::move(maker)),
        _reporter(reporter),
        _config(std::move(config)),
        _buffer(_client->buffer()),
        _book_rows(_config.book_depth) {
        schedule_flush();
    }

    TsdbSink::~TsdbSink() {
        close();
    }

    std::string TsdbSink::table(const std::string_view name) const {
        return _config.table_prefix + std::string(name);
    }

    void TsdbSink::make_tables(std::vector<TableSchema> tables) {
        if (!_maker) {
            return; // made already
        }
        _setup = std::make_unique<TableSetup>(_home, std::move(_maker), std::move(tables), _reporter, _config.setup_retry, [this] {
            _ready = true;
            flush();
        });
    }

    void TsdbSink::wrote() {
        ++_stats.rows_written;
        if (_buffer.size() >= _config.max_buffer_bytes) {
            flush();
        }
    }

    void TsdbSink::refused(const TsdbError& error) {
        ++_stats.rows_refused;
        if (!_refusal_told) {
            _refusal_told = true;
            _reporter.error("tsdb: a line refused, and others like it counted: {}: {}", to_string(error.errc), error.detail);
        }
    }

    void TsdbSink::write_book(const std::string_view table, const OrderBookDeltas& deltas) {
        if (_config.book_depth == 0) {
            return;
        }
        if (!_client) {
            ++_stats.rows_dropped;
            return;
        }
        const auto written = _book_rows.write(_buffer, table, deltas);
        if (!written) {
            if (written.error().errc == TsdbErrc::book_stale) {
                ++_stats.books_stale; // the book goes on with the next
                return;
            }
            if (written.error().errc == TsdbErrc::book_refused) {
                ++_stats.books_refused; // forgotten by the rows, until a snapshot
                return;
            }
            return refused(written.error());
        }
        if (*written) {
            wrote();
        }
    }

    void TsdbSink::flush() {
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
                    _reporter.error("tsdb: the tables are not made yet; dropping lines meanwhile");
                }
            }
            return;
        }

        const auto rows = _buffer.rows();
        const auto sent = _client->send(std::exchange(_buffer, _client->buffer()));
        if (sent) {
            if (_dropping) {
                _dropping = false;
                _reporter.info("tsdb: sending again");
            }
            return;
        }
        // The lines were handed over, and are gone whatever the client said.
        _stats.rows_dropped += rows;
        if (sent.error() == ilp::errc::queue_full && !_dropping) {
            _dropping = true;
            _reporter.error("tsdb: too much waiting to be sent; dropping lines until it goes");
        }
    }

    bool TsdbSink::flush_and_wait(const std::chrono::milliseconds wait) {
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

    void TsdbSink::close() {
        if (!_client) {
            return;
        }
        _flush_timer.cancel();
        _setup.reset();
        if (_ready && !flush_and_wait(_config.close_wait)) {
            _reporter.error("tsdb: stopped before all that was written went");
        } else if (!_ready && !_buffer.empty()) {
            _reporter.error("tsdb: stopped before the tables were made; {} lines not written", _buffer.rows());
        }
        _client->close();
        _loop->stop();
        _client.reset(); // with no thread running its loop
    }

    ilp::IlpStats TsdbSink::client_stats() const noexcept {
        return _client ? _client->stats() : ilp::IlpStats{};
    }

    void TsdbSink::report_failures() {
        if (auto failed = _failures->take()) {
            const auto& [failure, count] = *failed;
            if (!_failing) {
                _failing = true;
                _sent_when_failing = client_stats().rows_sent;
                const auto detail = failure.message.empty() ? failure.cause.message() : failure.message;
                _reporter.error("tsdb: {} batch(es) of lines lost, {}: {}", count, failure.error.message(), detail);
            }
            return;
        }
        if (_failing && client_stats().rows_sent > _sent_when_failing) {
            _failing = false;
            _reporter.info("tsdb: lines taken again");
        }
    }

    void TsdbSink::schedule_flush() {
        if (_config.flush_every.count() <= 0) {
            return;
        }
        _flush_timer = _home.after(_config.flush_every, [this] {
            flush();
            schedule_flush();
        });
    }
}
