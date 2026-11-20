#pragma once

#include <chrono>
#include <optional>
#include <vector>

#include "adapter/okx/protocol/msg/Balance.h"
#include "adapter/okx/protocol/msg/Push.h"
#include "tools/protocol/DecimalText.h"

namespace scoof::okx {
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
