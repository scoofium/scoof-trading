#pragma once

#include <chrono>
#include <string_view>

#include "robot/setup/TradingPlan.h"

namespace scoof::robot {
    // What a run of the robot is, for an addon to tell of it, as a dashboard shows it: the plan,
    // where it trades, and since when. It views what it names, which outlives the addon.
    struct RobotRun final {
        const TradingPlan& plan;
        std::string_view venue;       // as the program names it, e.g. "bybit"
        std::string_view environment; // e.g. "demo"
        std::chrono::milliseconds started{}; // by the node's clock, since the Unix epoch
    };
}
