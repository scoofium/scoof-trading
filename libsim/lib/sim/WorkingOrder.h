#pragma once

#include <optional>

#include "domain/Identifier.h"
#include "domain/Price.h"
#include "domain/Quantity.h"
#include "order/OrderSide.h"
#include "order/OrderType.h"
#include "order/TimeInForce.h"

namespace scoof::sim {
    // An order as the matcher works it: what of it is still to fill, at what terms.
    struct WorkingOrder final {
        ClientOrderId id;
        OrderSide side = OrderSide::Buy;
        OrderType type = OrderType::Market;
        Quantity<> leaves;
        std::optional<Price<>> price{};
        std::optional<Price<>> trigger_price{};
        TimeInForce time_in_force = TimeInForce::GoodTillCancel;
        bool post_only = false;
        bool triggered = false; // a stop order working as a market or limit order
    };
}
