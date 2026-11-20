#include "output/report/ConsoleReporter.h"

#include <chrono>
#include <cstdio>
#include <print>

#include "output/report/StampedLine.h"

namespace scoof::output {
    void ConsoleReporter::write(const ReportLevel level, const std::string_view line) {
        if (!wants(level)) {
            return;
        }
        std::FILE* const out = level == ReportLevel::error ? stderr : stdout;
        if (_stamps == Stamps::stamped) {
            std::println(out, "{}", stamped_line(std::chrono::system_clock::now(), line));
        } else {
            std::println(out, "{}", line);
        }
        // Each line as it comes, even to a file or a pipe, where the standard output would keep it
        // back, and so out of turn with the errors, which go out at once. Nothing to tell of a
        // console that is gone.
        static_cast<void>(std::fflush(out));
    }
}
