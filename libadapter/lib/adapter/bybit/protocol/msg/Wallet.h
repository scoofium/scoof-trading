#pragma once

#include <vector>

#include "adapter/bybit/protocol/PrivateUpdate.h"
#include "adapter/bybit/protocol/msg/CoinBalance.h"

namespace scoof::bybit {
    // An account's balances as of a change, from topic "wallet": each coin's, without the totals
    // in USD, which are not read.
    struct Wallet final {
        std::vector<CoinBalance> coins;
    };

    using WalletUpdate = PrivateUpdate<Wallet>;
}
