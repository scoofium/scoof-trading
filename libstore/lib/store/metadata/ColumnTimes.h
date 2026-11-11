#pragma once

#include <chrono>

namespace scoof::store {
    // The least and the greatest value of a time column, as the statistics of a file's row
    // groups say, to the millisecond, UTC: what time the file spans, from its footer alone.
    struct ColumnTimes final {
        std::chrono::sys_time<std::chrono::milliseconds> least{};
        std::chrono::sys_time<std::chrono::milliseconds> greatest{};

        friend bool operator==(const ColumnTimes&, const ColumnTimes&) = default;
    };
}
