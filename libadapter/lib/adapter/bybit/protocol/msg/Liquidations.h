#pragma once

#include <chrono>
#include <vector>

#include "adapter/bybit/protocol/msg/Liquidation.h"

namespace scoof::bybit {
    // A push of topic "allLiquidation.<symbol>": every liquidation of the symbol since the last
    // one, which Bybit makes every 500 ms when there are any.
    struct Liquidations final {
        std::chrono::milliseconds ts{};
        std::vector<Liquidation> data;
    };
}
