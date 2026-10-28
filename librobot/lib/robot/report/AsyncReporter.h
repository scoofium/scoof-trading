#pragma once

#include <cstdint>
#include <memory>
#include <string_view>

#include "output/sink/Sink.h"
#include "output/writer/AsyncWriter.h"
#include "output/writer/AsyncWriterOptions.h"
#include "robot/report/ReportLevel.h"
#include "robot/report/Reporter.h"

namespace scoof::robot {
    // Writes the lines of `least` and above to a sink from a thread of its own, so that the
    // thread that reports, the event loop's live, never waits for a terminal, a pipe or a disk:
    // it copies the line and goes on. A line that finds the writer too far behind is dropped
    // and counted, never waited for.
    //
    // Errors are never dropped, nor late: each is also written at once to the standard error,
    // and flushed. Whether they go to the sink too is `errors`: not for the standard output,
    // where they would show twice on a terminal, but for a log, which should hold them all.
    //
    // A line still on its way when the process dies at once, as on SIGKILL, is lost; errors are
    // not, being written before write() returns.
    class AsyncReporter final: public Reporter {
    public:
        enum class Errors: std::uint8_t {
            stderr_only,     // to the standard error, at once
            stderr_and_sink, // and to the sink, in their turn
        };

        struct Options final {
            ReportLevel least = ReportLevel::info;
            Errors errors = Errors::stderr_only;
            // Each line in the sink after the UTC time it was written at and its level, as a
            // log has them; the lines alone if not.
            bool stamped = false;
            output::AsyncWriterOptions writer{};
        };

        // Writes to `sink`. The thread that makes it is ready to report without allocating:
        // make it on the thread that reports.
        AsyncReporter(std::unique_ptr<output::Sink> sink, Options options);

        // Writes what is left, and says on the standard error how many lines were dropped, if any.
        ~AsyncReporter() override;

        AsyncReporter(const AsyncReporter&) = delete;
        AsyncReporter& operator=(const AsyncReporter&) = delete;

        [[nodiscard]]
        bool wants(ReportLevel level) const noexcept override {
            return level >= _options.least;
        }

        void write(ReportLevel level, std::string_view line) override;

        // Waits until every line written before is in the sink, and the sink flushed: for tests,
        // and orderly ends.
        void flush();

        // Lines dropped as the writer was too far behind.
        [[nodiscard]]
        std::uint64_t dropped() const noexcept {
            return _writer.dropped();
        }

    private:
        Options _options;
        output::AsyncWriter _writer;
    };
}
