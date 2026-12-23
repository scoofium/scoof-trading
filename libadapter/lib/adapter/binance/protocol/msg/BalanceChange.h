#pragma once

#include <string>

#include "tools/protocol/DecimalText.h"

namespace scoof::binance {
    // An asset's balance of an ACCOUNT_UPDATE, as it stands after it.
    struct BalanceChange final {
        std::string asset;
        protocol::Decimal wallet_balance{0, 0};
    };
}
