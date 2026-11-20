#pragma once

#include <chrono>
#include <string>

#include "adapter/bybit/protocol/enums/Side.h"
#include "tools/protocol/DecimalText.h"

namespace scoof::bybit {
    // A position Bybit liquidated, from topic "allLiquidation.<symbol>", of linear and inverse
    // contracts only.
    struct Liquidation final {
        std::chrono::milliseconds time{};
        std::string symbol;
        // The position's side, not the closing order's: Buy is a long liquidated, Sell a short.
        Side side = Side::Buy;
        protocol::Decimal size{0, 0};
        protocol::Decimal price{0, 0}; // the bankruptcy price
    };
}
