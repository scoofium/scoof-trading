#pragma once

#include <chrono>
#include <cstddef>
#include <expected>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

#include "connect/ilp/IlpBuffer.h"
#include "connect/ilp/IlpClient.h"
#include "connect/ilp/IlpEndpoint.h"
#include "connect/ilp/IlpOptions.h"
#include "connect/ilp/IlpStats.h"
#include "connect/io/IOContext.h"
#include "connect/io/Timer.h"
#include "model/book/OrderBookDeltas.h"
#include "output/report/Reporter.h"
#include "tsdb/backend/TableMaker.h"
#include "tsdb/backend/TsdbBackend.h"
#include "tsdb/book/BookRows.h"
#include "tsdb/error/TsdbError.h"
#include "tsdb/row/RowWriter.h"
#include "tsdb/sink/IlpFailures.h"
#include "tsdb/sink/TableSetup.h"
#include "tsdb/sink/TsdbSinkConfig.h"
#include "tsdb/sink/TsdbSinkStats.h"
#include "tsdb/table/TableSchema.h"

namespace scoof::tsdb {
    namespace details {
        class SendingLoop;
    }

    // Where a program writes the model's values for a time-series database, on its own loop, its
    // "home", as the robot's node or the collector's feed: each a line of libtsdb's, kept in a
    // buffer, handed every TsdbSinkConfig::flush_every to an IlpClient that sends from a loop and a
    // thread of the sink's own, so that the home loop never waits for the database.
    //
    // Lines go only once make_tables() has made the tables, through the backend's TableMaker, as a
    // database might make those of lines it has no table for itself, of other types; until then a
    // buffer grown past its largest is dropped. What fails, what is dropped and what is refused is told to the
    // reporter, once each, until lines go and are taken again.
    //
    // On the home loop's thread, but for the client's own; `home` and `reporter` must outlive it.
    // Destroy it, or close() it, on that thread while the loop does not run, or from it.
    class TsdbSink final {
    public:
        // A sink of the database at `endpoint`, of `backend`'s kind, which need not outlive the
        // call: `options` are the program's, to which the backend adds its own. An error when its
        // clients cannot be made, as of TLS that cannot be set up; a server not there is tried
        // until it is.
        [[nodiscard]]
        static std::expected<std::unique_ptr<TsdbSink>, std::error_code> create(const io::IOContext& home, const TsdbBackend& backend, const ilp::IlpEndpoint& endpoint,
                                                                                const ilp::IlpOptions& options, output::Reporter& reporter, TsdbSinkConfig config = {});

        ~TsdbSink();

        TsdbSink(const TsdbSink&) = delete;
        TsdbSink& operator=(const TsdbSink&) = delete;

        // `name` with the prefix: a table's as it is made and written.
        [[nodiscard]]
        std::string table(std::string_view name) const;

        // Makes `tables`, unless the database has them already, until they are; lines go from then
        // on. Called once.
        void make_tables(std::vector<TableSchema> tables);

        [[nodiscard]]
        bool ready() const noexcept {
            return _ready;
        }

        // Writes `item` as a line of `table`, as write_row() does; once closed, drops it, counted,
        // as nothing would send it.
        template<HasTsdbTable T>
        void write(const std::string_view table, const T& item) {
            if (!_client) {
                ++_stats.rows_dropped;
                return;
            }
            if (const auto written = write_row(_buffer, table, item); !written) {
                return refused(written.error());
            }
            wrote();
        }

        // Writes the book of `deltas`' instrument after them, as BookRows does, to `table`; nothing
        // without book depth. A stale update is passed over; a book that cannot take an update
        // waits for its next snapshot. Once closed, drops it, as write() does.
        void write_book(std::string_view table, const OrderBookDeltas& deltas);

        // Hands the buffer to the client now, if the tables are made, and reports what the
        // client told of failing; besides every flush_every.
        void flush();

        // Flushes, and waits, until everything handed on has gone or failed, for at most `wait`:
        // whether it all did.
        [[nodiscard]]
        bool flush_and_wait(std::chrono::milliseconds wait);

        // Flushes, waits up to TsdbSinkConfig::close_wait for what is still to go, and stops
        // sending, for good: what a program does as it ends. Destroying the sink does it too.
        void close();

        [[nodiscard]]
        const TsdbSinkStats& stats() const noexcept {
            return _stats;
        }

        [[nodiscard]]
        ilp::IlpStats client_stats() const noexcept;

        [[nodiscard]]
        const TsdbSinkConfig& config() const noexcept {
            return _config;
        }

    private:
        TsdbSink(const io::IOContext& home, std::unique_ptr<details::SendingLoop> loop, std::unique_ptr<IlpFailures> failures, ilp::IlpClient client,
                 std::unique_ptr<TableMaker> maker, output::Reporter& reporter, TsdbSinkConfig config);

        void wrote();
        void refused(const TsdbError& error);
        void report_failures();
        void schedule_flush();

        const io::IOContext& _home;
        std::unique_ptr<details::SendingLoop> _loop;
        std::unique_ptr<IlpFailures> _failures;
        std::optional<ilp::IlpClient> _client; // reset once closed, with its loop stopped
        std::unique_ptr<TableMaker> _maker; // until made the tables' setup's
        output::Reporter& _reporter;
        TsdbSinkConfig _config;

        ilp::IlpBuffer _buffer;
        BookRows _book_rows;
        TsdbSinkStats _stats;
        std::unique_ptr<TableSetup> _setup;
        bool _ready{false};

        // What was told, so that it is told once until it ends.
        bool _failing{false};
        std::size_t _sent_when_failing{0}; // the client's rows sent, when it failed
        bool _dropping{false};
        bool _refusal_told{false};
        bool _unready_told{false};

        io::Timer _flush_timer;
    };
}
