#pragma once

#include <optional>
#include <string>

#include "protocol/common/DecimalText.h"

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
}
