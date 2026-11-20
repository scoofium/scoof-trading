#pragma once

#include <chrono>
#include <string>
#include <string_view>

namespace scoof::output {
    // `line` as a stamped ConsoleReporter writes it: after `now`, UTC, to the second, as
    // "2026-11-01 10:00:00 recording trades of ...".
    [[nodiscard]]
    std::string stamped_line(std::chrono::system_clock::time_point now, std::string_view line);
}
