#pragma once

#include <chrono>
#include <optional>
#include <string>
#include <vector>

#include "common/DecimalText.h"
#include "okx/msg/Push.h"

namespace scoof::okx {
    // One currency of an account. Fields that do not apply to the account mode are absent.
    struct Balance final {
        std::string ccy;
        std::optional<protocol::Decimal> equity;
        std::optional<protocol::Decimal> cash_balance;
        std::optional<protocol::Decimal> available_balance;
        std::optional<protocol::Decimal> available_equity;
        std::optional<protocol::Decimal> frozen_balance;
        std::optional<protocol::Decimal> order_frozen;
        std::optional<protocol::Decimal> liability;
        std::optional<protocol::Decimal> upl;
        std::optional<protocol::Decimal> equity_usd;
        std::chrono::milliseconds updated_time{};
    };

    // An account's balances as of a change, from channel "account". The totals are in USD.
    struct Account final {
        std::chrono::milliseconds updated_time{};
        std::optional<protocol::Decimal> total_equity;
        std::optional<protocol::Decimal> isolated_equity;
        std::optional<protocol::Decimal> adjusted_equity;
        std::optional<protocol::Decimal> order_frozen;
        std::optional<protocol::Decimal> imr;
        std::optional<protocol::Decimal> mmr;
        std::optional<protocol::Decimal> margin_ratio;
        std::optional<protocol::Decimal> notional_usd;
        std::vector<Balance> details;
    };

    using AccountUpdate = Push<Account>;
}
