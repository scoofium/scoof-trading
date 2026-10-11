#pragma once

#include <functional>

#include "engine/risk/RiskDenial.h"
#include "engine/risk/TradingState.h"
#include "model/order/Order.h"

namespace scoof {
    // What the risk engine tells: each command it denies, and each change of the trading state.
    struct RiskListener final {
        std::function<void(const Order& order, RiskDenial reason)> on_denied{};
        std::function<void(TradingState state)> on_state{};
    };
}
