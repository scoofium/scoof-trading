#pragma once

#include <vector>

#include "adapter/binance/protocol/msg/AssetBalance.h"

namespace scoof::binance {
    // GET /fapi/v3/balance.
    struct AssetBalances final {
        std::vector<AssetBalance> balances;
    };
}
