#pragma once

#include <chrono>
#include <optional>
#include <string>

#include "adapter/binance/protocol/enums/PositionSide.h"
#include "tools/protocol/DecimalText.h"

namespace scoof::binance {
    // A position of GET /fapi/v3/positionRisk, which lists those open, or with open orders.
    struct PositionRisk final {
        std::string symbol;
        PositionSide position_side = PositionSide::Both;
        protocol::Decimal amount{0, 0}; // below zero for a short
        protocol::Decimal entry_price{0, 0};
        std::optional<protocol::Decimal> breakeven_price{};
        std::optional<protocol::Decimal> mark_price{};
        std::optional<protocol::Decimal> unrealized_profit{};
        std::optional<protocol::Decimal> liquidation_price{};
        std::string margin_asset{};
        std::chrono::milliseconds update_time{};
    };
}
