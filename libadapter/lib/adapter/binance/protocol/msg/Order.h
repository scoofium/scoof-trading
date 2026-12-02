#pragma once

#include <chrono>
#include <cstdint>
#include <optional>
#include <string>

#include "adapter/binance/protocol/enums/OrderStatus.h"
#include "adapter/binance/protocol/enums/OrderType.h"
#include "adapter/binance/protocol/enums/PositionSide.h"
#include "adapter/binance/protocol/enums/Side.h"
#include "adapter/binance/protocol/enums/TimeInForce.h"
#include "tools/protocol/DecimalText.h"

namespace scoof::binance {
    // An order as the REST API answers with it: POST, PUT, DELETE and GET /fapi/v1/order, and
    // GET /fapi/v1/openOrders.
    struct Order final {
        std::uint64_t order_id = 0;
        std::string symbol;
        OrderStatus status = OrderStatus::New;
        std::string client_order_id;
        protocol::Decimal price{0, 0};
        std::optional<protocol::Decimal> average_price{};
        protocol::Decimal quantity{0, 0};
        protocol::Decimal executed_quantity{0, 0};
        std::optional<TimeInForce> time_in_force{};
        OrderType type = OrderType::Limit;
        bool reduce_only = false;
        bool close_position = false;
        Side side = Side::Buy;
        PositionSide position_side = PositionSide::Both;
        std::optional<protocol::Decimal> stop_price{};
        std::optional<std::chrono::milliseconds> time{}; // when it was placed; not in every answer
        std::chrono::milliseconds update_time{};
    };
}
