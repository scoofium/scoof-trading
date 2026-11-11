#pragma once

#include <chrono>
#include <string>
#include <string_view>

#include "cli/Log.h"

namespace scoof::cli {
    // `line` as the console log writes it: stamped with `now`, UTC, to the second, as
    // "2026-11-01 10:00:00 recording trades of ...".
    [[nodiscard]]
    std::string stamped_line(std::chrono::system_clock::time_point now, std::string_view line);

    // A Log of the standard output, and its errors of the standard error, each line stamped
    // with when it was written, and flushed at once, so that a log a program's output is
    // redirected to is never behind.
    [[nodiscard]]
    Log console_log();
}
