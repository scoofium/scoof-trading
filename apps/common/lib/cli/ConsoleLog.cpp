#include "cli/ConsoleLog.h"

#include <cstdio>
#include <format>
#include <print>

namespace scoof::cli {
    namespace {
        void write_line(std::FILE* to, const std::string_view line) {
            std::println(to, "{}", stamped_line(std::chrono::system_clock::now(), line));
            static_cast<void>(std::fflush(to)); // nothing to tell of a console that is gone
        }
    }

    std::string stamped_line(const std::chrono::system_clock::time_point now, const std::string_view line) {
        return std::format("{:%F %T} {}", std::chrono::floor<std::chrono::seconds>(now), line);
    }

    Log console_log() {
        return Log{
            .info = [](const std::string_view line) { write_line(stdout, line); },
            .error = [](const std::string_view line) { write_line(stderr, line); },
        };
    }
}
