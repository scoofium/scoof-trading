#pragma once

#include <chrono>
#include <cstdint>
#include <optional>
#include <vector>

#include "order/event/OrderFilled.h"
#include "position/Position.h"
#include "risk/RiskEngine.h"
#include "sim/backtest/VenueResult.h"

namespace scoof::sim {
    struct BacktestResult final {
        std::uint64_t items = 0;           // replayed
        std::chrono::milliseconds start{}; // when the strategies started
        std::chrono::milliseconds end{};   // the clock's time when they stopped
        std::vector<OrderFilled> fills;    // every fill, in order
        std::vector<Position> positions;   // as each instrument's was left, by instrument id
        std::vector<VenueResult> venues;   // in the order added
        ExecutionStats execution{};
        std::optional<RiskStats> risk{};
    };
}
