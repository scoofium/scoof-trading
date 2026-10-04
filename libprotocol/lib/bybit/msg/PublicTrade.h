#pragma once

#include <chrono>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "bybit/enums/Side.h"
#include "bybit/enums/TickDirection.h"
#include "common/DecimalText.h"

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

    // A push of topic "publicTrade.<symbol>", oldest trade first.
    struct PublicTrades final {
        std::chrono::milliseconds ts{};
        std::vector<PublicTrade> trades;
    };
}
