#pragma once

#include <chrono>
#include <string>

#include "adapter/binance/protocol/enums/OrderStatus.h"
#include "adapter/binance/protocol/enums/Side.h"
#include "tools/protocol/DecimalText.h"

namespace scoof::binance {
    // An order Binance placed to liquidate a position: a push of "<symbol>@forceOrder", the
    // largest of each symbol's within a second, so a sample. Its side is the order's: a sell
    // liquidates a long. Its price is the order's limit, which Binance sets at the bankruptcy
    // price.
    struct ForceOrder final {
        std::chrono::milliseconds event_time{};
        std::string symbol;
        Side side = Side::Sell;
        protocol::Decimal quantity{0, 0};
        protocol::Decimal price{0, 0};
        protocol::Decimal average_price{0, 0};
        OrderStatus status = OrderStatus::Filled;
        protocol::Decimal last_filled{0, 0};
        protocol::Decimal filled{0, 0};
        std::chrono::milliseconds time{}; // of its trade
    };
}
