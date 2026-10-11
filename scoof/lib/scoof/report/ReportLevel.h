#pragma once

#include <cstdint>

namespace scoof::robot {
    // How much a line of a run's report matters, least first.
    enum class ReportLevel: std::uint8_t {
        detail, // what happens all the time: each bar a strategy takes
        info,   // what a run is told of once, or seldom: its orders, its positions, its summary
        error,  // what went wrong
    };
}
