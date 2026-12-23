#pragma once

#include <chrono>
#include <string>

#include "adapter/bybit/protocol/enums/Side.h"
#include "tools/protocol/DecimalText.h"

namespace scoof::bybit {
    struct PublicTrade final {
        std::chrono::milliseconds time{};
        std::string symbol;
        Side side = Side::Buy; // the taker's
        protocol::Decimal size{0, 0};
        protocol::Decimal price{0, 0};
        std::string trade_id;
    };
}
