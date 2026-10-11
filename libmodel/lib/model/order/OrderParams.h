#pragma once

#include <optional>

#include "model/domain/Identifier.h"
#include "model/domain/Price.h"
#include "model/domain/Quantity.h"
#include "model/order/OrderSide.h"
#include "model/order/OrderType.h"
#include "model/order/TimeInForce.h"

namespace scoof {
    // What an order is asked to be.
    struct OrderParams final {
        ClientOrderId client_order_id;
        OrderSide side = OrderSide::Buy;
        OrderType type = OrderType::Market;
        Quantity<> quantity;
        std::optional<Price<>> price{};         // limit and stop-limit orders
        std::optional<Price<>> trigger_price{}; // stop orders
        TimeInForce time_in_force = TimeInForce::GoodTillCancel;
        bool post_only = false;   // a limit order rejected rather than taking liquidity
        bool reduce_only = false; // only ever reduces a position
    };
}
