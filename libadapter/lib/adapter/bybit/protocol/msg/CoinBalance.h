#pragma once

#include <optional>
#include <string>

#include "tools/protocol/DecimalText.h"

namespace scoof::bybit {
    // One coin of a wallet. Fields that do not apply to the account type are absent.
    struct CoinBalance final {
        std::string coin;
        std::optional<protocol::Decimal> wallet_balance;
        std::optional<protocol::Decimal> locked;
    };
}
