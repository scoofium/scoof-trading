#pragma once

#include <chrono>
#include <vector>

#include "adapter/binance/protocol/msg/BalanceChange.h"
#include "adapter/binance/protocol/msg/PositionChange.h"

namespace scoof::binance {
    // ACCOUNT_UPDATE of the user data stream: the balances and positions that changed. Funding of
    // a cross position changes the balance alone, with no position.
    struct AccountUpdate final {
        std::chrono::milliseconds transaction_time{};
        std::vector<BalanceChange> balances;
        std::vector<PositionChange> positions;
    };
}
