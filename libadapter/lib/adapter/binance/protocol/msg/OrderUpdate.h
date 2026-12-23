#pragma once

#include <chrono>
#include <cstdint>
#include <optional>
#include <string>

#include "adapter/binance/protocol/enums/ExecutionType.h"
#include "adapter/binance/protocol/enums/OrderType.h"
#include "adapter/binance/protocol/enums/PositionSide.h"
#include "adapter/binance/protocol/enums/Side.h"
#include "adapter/binance/protocol/enums/TimeInForce.h"
#include "tools/protocol/DecimalText.h"

namespace scoof::binance {
    // ORDER_TRADE_UPDATE of the user data stream: an order as it stands after what
    // `execution_type` says happened to it, a trade among them, whose fill this push is too:
    // Binance has no stream of fills apart from the orders'.
    struct OrderUpdate final {
        std::chrono::milliseconds transaction_time{};
        std::string symbol;
        std::string client_order_id;
        Side side = Side::Buy;
        OrderType order_type = OrderType::Limit;
        std::optional<TimeInForce> time_in_force{};
        protocol::Decimal quantity{0, 0};
        protocol::Decimal price{0, 0};      // zero for a market order
        protocol::Decimal stop_price{0, 0}; // a conditional order's trigger, zero otherwise
        ExecutionType execution_type = ExecutionType::New;
        std::uint64_t order_id = 0;
        protocol::Decimal last_filled_quantity{0, 0}; // of this trade, zero for any other execution
        protocol::Decimal last_filled_price{0, 0};
        std::string commission_asset;                  // of a trade; empty otherwise
        std::optional<protocol::Decimal> commission{}; // of a trade, below zero for a rebate
        std::chrono::milliseconds trade_time{};
        std::uint64_t trade_id = 0; // of a trade, 0 otherwise
        bool maker = false;
        bool reduce_only = false;
        std::optional<OrderType> original_type{};
        PositionSide position_side = PositionSide::Both;
        bool close_position = false;
    };
}
