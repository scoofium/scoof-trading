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
#include "quest/book/BookRows.h"
#include "quest/error/QuestError.h"
#include "quest/row/RowWriter.h"
#include "quest/sink/IlpFailures.h"
#include "quest/sink/QuestSinkConfig.h"
#include "quest/sink/QuestSinkStats.h"
#include "quest/sink/TableSetup.h"

namespace scoof::quest {
    namespace details {
        class SendingLoop;
    }

    // Where a program writes the model's values for QuestDB, on its own loop, its "home", as the
    // robot's node or the collector's feed: each a line of libquest's, kept in a buffer, handed
    // every QuestSinkConfig::flush_every to an IlpClient that sends from a loop and a thread of
    // the sink's own, so that the home loop never waits for QuestDB.
    //
    // Lines go only once make_tables() has made the tables, through /exec, as QuestDB would make
    // those of lines it has no table for itself, of other types; until then a buffer grown past
    // its largest is dropped. What fails, what is dropped and what is refused is told to the
    // reporter, once each, until lines go and are taken again.
    //
    // On the home loop's thread, but for the client's own; `home` and `reporter` must outlive it.
    // Destroy it, or close() it, on that thread while the loop does not run, or from it.
    class QuestSink final {
    public:
        // A sink of the QuestDB at `endpoint`. An error when its clients cannot be made, as of TLS
        // that cannot be set up; a server not there is tried until it is.
        [[nodiscard]]
        static std::expected<std::unique_ptr<QuestSink>, std::error_code> create(const io::IOContext& home, const ilp::IlpEndpoint& endpoint, const ilp::IlpOptions& options,
                                                                                 output::Reporter& reporter, QuestSinkConfig config = {});

        ~QuestSink();

        QuestSink(const QuestSink&) = delete;
        QuestSink& operator=(const QuestSink&) = delete;

        // `name` with the prefix: a table's as it is made and written.
        [[nodiscard]]
        std::string table(std::string_view name) const;

        // Makes the tables of `statements`, each a CREATE TABLE IF NOT EXISTS, until they are;
        // lines go from then on. Called once.
        void make_tables(std::vector<std::string> statements);

        [[nodiscard]]
        bool ready() const noexcept {
            return _ready;
        }

        // Writes `item` as a line of `table`, as write_row() does.
        template<HasQuestTable T>
        void write(const std::string_view table, const T& item) {
            if (const auto written = write_row(_buffer, table, item); !written) {
                return refused(written.error());
            }
            wrote();
        }

        // Writes the book of `deltas`' instrument after them, as BookRows does, to `table`; nothing
        // without book depth. A book that missed an update waits for its next snapshot.
        void write_book(std::string_view table, const OrderBookDeltas& deltas);

        // Hands the buffer to the client now, if the tables are made, and reports what the
        // client told of failing; besides every flush_every.
        void flush();

        // Flushes, and waits, until everything handed on has gone or failed, for at most `wait`:
        // whether it all did.
        [[nodiscard]]
        bool flush_and_wait(std::chrono::milliseconds wait);

        // Flushes, waits up to QuestSinkConfig::close_wait for what is still to go, and stops
        // sending, for good: what a program does as it ends. Destroying the sink does it too.
        void close();

        [[nodiscard]]
        const QuestSinkStats& stats() const noexcept {
            return _stats;
        }

        [[nodiscard]]
        ilp::IlpStats client_stats() const noexcept;

        [[nodiscard]]
        const QuestSinkConfig& config() const noexcept {
            return _config;
        }

    private:
        QuestSink(const io::IOContext& home, std::unique_ptr<details::SendingLoop> loop, std::unique_ptr<IlpFailures> failures, ilp::IlpClient client,
                  https::HttpsClient exec, std::string authorization, output::Reporter& reporter, QuestSinkConfig config);

        void wrote();
        void refused(const QuestError& error);
        void report_failures();
        void schedule_flush();

        const io::IOContext& _home;
        std::unique_ptr<details::SendingLoop> _loop;
        std::unique_ptr<IlpFailures> _failures;
        std::optional<ilp::IlpClient> _client; // reset once closed, with its loop stopped
        std::optional<https::HttpsClient> _exec; // until made the tables' setup's
        std::string _authorization;
        output::Reporter& _reporter;
        QuestSinkConfig _config;

        ilp::IlpBuffer _buffer;
        BookRows _book_rows;
        QuestSinkStats _stats;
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
