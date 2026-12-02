#pragma once

#include <optional>
#include <string>

#include "adapter/binance/protocol/enums/PositionSide.h"
#include "tools/protocol/DecimalText.h"

namespace scoof::binance {
    // A position of an ACCOUNT_UPDATE, as it stands after it: one that changed.
    struct PositionChange final {
        std::string symbol;
        protocol::Decimal amount{0, 0}; // below zero for a short
        protocol::Decimal entry_price{0, 0};
        std::optional<protocol::Decimal> breakeven_price{};
        std::optional<protocol::Decimal> accumulated_realized{}; // before fees
        std::optional<protocol::Decimal> unrealized_profit{};
        std::string margin_type; // "cross" or "isolated"
        PositionSide position_side = PositionSide::Both;
    };
}
