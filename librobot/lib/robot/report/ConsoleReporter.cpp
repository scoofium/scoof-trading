#include "robot/report/ConsoleReporter.h"

#include <cstdio>
#include <print>

namespace scoof::robot {
    void ConsoleReporter::write(const ReportLevel level, const std::string_view line) {
        if (!wants(level)) {
            return;
        }
        std::FILE* const out = level == ReportLevel::error ? stderr : stdout;
        std::println(out, "{}", line);
        // Each line as it comes, even to a file or a pipe, where the standard output would keep it
        // back, and so out of turn with the errors, which go out at once.
        std::fflush(out);
    }
}
