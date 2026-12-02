#pragma once

#include <vector>

#include "adapter/binance/protocol/msg/AggTrade.h"

namespace scoof::binance {
    // GET /fapi/v1/aggTrades: oldest first.
    struct AggTrades final {
        std::vector<AggTrade> trades;
    };
}
