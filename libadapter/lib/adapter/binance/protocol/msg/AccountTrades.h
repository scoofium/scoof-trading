#pragma once

#include <vector>

#include "adapter/binance/protocol/msg/AccountTrade.h"

namespace scoof::binance {
    // GET /fapi/v1/userTrades: oldest first.
    struct AccountTrades final {
        std::vector<AccountTrade> trades;
    };
}
