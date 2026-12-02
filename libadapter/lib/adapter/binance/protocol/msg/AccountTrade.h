#pragma once

#include <chrono>
#include <cstdint>
#include <string>

#include "adapter/binance/protocol/enums/PositionSide.h"
#include "adapter/binance/protocol/enums/Side.h"
#include "tools/protocol/DecimalText.h"

namespace scoof::binance {
    // A fill of one of the account's orders, as GET /fapi/v1/userTrades lists it: what an
    // ORDER_TRADE_UPDATE of a trade says of it, for one the stream may have missed.
    struct AccountTrade final {
        std::string symbol;
        std::uint64_t id = 0; // the trade's
        std::uint64_t order_id = 0;
        Side side = Side::Buy;
        PositionSide position_side = PositionSide::Both;
        protocol::Decimal price{0, 0};
        protocol::Decimal quantity{0, 0};
        protocol::Decimal commission{0, 0}; // what was charged, as the stream's trades say it
        std::string commission_asset;
        std::chrono::milliseconds time{};
        bool maker = false;
    };
}
