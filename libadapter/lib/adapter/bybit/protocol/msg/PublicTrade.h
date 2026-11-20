#pragma once

#include <chrono>
#include <cstdint>
#include <optional>
#include <string>

#include "adapter/bybit/protocol/enums/Side.h"
#include "adapter/bybit/protocol/enums/TickDirection.h"
#include "tools/protocol/DecimalText.h"

namespace scoof::bybit {
    struct PublicTrade final {
        std::chrono::milliseconds time{};
        std::string symbol;
        Side side = Side::Buy; // the taker's
        protocol::Decimal size{0, 0};
        protocol::Decimal price{0, 0};
        std::optional<TickDirection> tick_direction; // absent for options
        std::string trade_id;
        bool block_trade = false;
        std::uint64_t seq = 0; // cross sequence; 0 if absent
    };
}
