#pragma once

#include <chrono>
#include <optional>
#include <string>

#include "protocol/common/DecimalText.h"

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
}
