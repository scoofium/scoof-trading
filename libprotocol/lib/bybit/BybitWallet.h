#pragma once

#include <optional>
#include <string>
#include <vector>

#include "bybit/BybitPrivateUpdate.h"
#include "common/DecimalText.h"

namespace scoof::bybit {
    // One coin of a wallet. Fields that do not apply to the account type are absent.
    struct CoinBalance final {
        std::string coin;
        std::optional<protocol::Decimal> equity;
        std::optional<protocol::Decimal> usd_value;
        std::optional<protocol::Decimal> wallet_balance;
        std::optional<protocol::Decimal> locked;
        std::optional<protocol::Decimal> borrow_amount;
        std::optional<protocol::Decimal> accrued_interest;
        std::optional<protocol::Decimal> total_order_im;
        std::optional<protocol::Decimal> total_position_im;
        std::optional<protocol::Decimal> total_position_mm;
        std::optional<protocol::Decimal> unrealised_pnl;
        std::optional<protocol::Decimal> cum_realised_pnl;
    };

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
