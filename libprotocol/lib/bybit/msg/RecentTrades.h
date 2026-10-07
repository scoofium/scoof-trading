#pragma once

#include <vector>

#include "bybit/enums/Category.h"
#include "bybit/msg/PublicTrade.h"

namespace scoof::bybit {
    // The latest trades from GET /v5/market/recent-trade, in the form the publicTrade topic sends
    // them; the REST API has no tick direction, so that is absent.
    struct RecentTrades final {
        Category category = Category::Linear;
        std::vector<PublicTrade> trades;
    };
}
