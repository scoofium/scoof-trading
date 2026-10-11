#pragma once

#include <optional>
#include <string>
#include <vector>

#include "protocol/bybit/PrivateUpdate.h"
#include "protocol/bybit/msg/CoinBalance.h"
#include "protocol/common/DecimalText.h"

namespace scoof::bybit {
    // An account's balances as of a change, from topic "wallet". The totals are in USD.
    struct Wallet final {
        std::string account_type; // e.g. "UNIFIED"
        std::optional<protocol::Decimal> account_im_rate;
        std::optional<protocol::Decimal> account_mm_rate;
        std::optional<protocol::Decimal> total_equity;
        std::optional<protocol::Decimal> total_wallet_balance;
        std::optional<protocol::Decimal> total_margin_balance;
        std::optional<protocol::Decimal> total_available_balance;
        std::optional<protocol::Decimal> total_perp_upl;
        std::optional<protocol::Decimal> total_initial_margin;
        std::optional<protocol::Decimal> total_maintenance_margin;
        std::vector<CoinBalance> coins;
    };

    using WalletUpdate = PrivateUpdate<Wallet>;
}
