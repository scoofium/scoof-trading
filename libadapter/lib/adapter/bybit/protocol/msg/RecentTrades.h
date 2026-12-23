#pragma once

#include <vector>

#include "adapter/bybit/protocol/msg/PublicTrade.h"

namespace scoof::bybit {
    // The latest trades from GET /v5/market/recent-trade, as the publicTrade topic sends them.
    struct RecentTrades final {
        std::vector<PublicTrade> trades;
    };
}
