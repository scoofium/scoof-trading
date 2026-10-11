#pragma once

#include <chrono>
#include <cstdint>
#include <optional>
#include <vector>

#include "engine/risk/RiskEngine.h"
#include "model/order/event/OrderFilled.h"
#include "model/position/Position.h"
#include "sim/backtest/RoundTrip.h"
#include "sim/backtest/VenueResult.h"

namespace scoof::sim {
    struct BacktestResult final {
        std::uint64_t items = 0;           // replayed
        std::chrono::milliseconds start{}; // when the strategies started
        std::chrono::milliseconds end{};   // the clock's time when they stopped
        std::vector<OrderFilled> fills;    // every fill, in order
        std::vector<RoundTrip> trades;     // the round trips the fills made, in the order they opened
        std::vector<Position> positions;   // as each instrument's was left, by instrument id
        std::vector<VenueResult> venues;   // in the order added
        ExecutionStats execution{};
        std::optional<RiskStats> risk{};
    };
}
