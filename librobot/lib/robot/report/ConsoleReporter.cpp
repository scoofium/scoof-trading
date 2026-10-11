#include "robot/report/ConsoleReporter.h"

#include <cstdio>
#include <print>

namespace scoof::robot {
    void ConsoleReporter::write(const ReportLevel level, const std::string_view line) {
        if (!wants(level)) {
            return;
        }
        std::println(level == ReportLevel::error ? stderr : stdout, "{}", line);
    }
}
