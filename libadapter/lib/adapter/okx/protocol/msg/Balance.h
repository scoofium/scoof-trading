#pragma once

#include <optional>
#include <string>

#include "tools/protocol/DecimalText.h"

namespace scoof::okx {
    // One currency of an account. Fields that do not apply to the account mode are absent.
    struct Balance final {
        std::string ccy;
        std::optional<protocol::Decimal> cash_balance;
        std::optional<protocol::Decimal> frozen_balance;
    };
}
