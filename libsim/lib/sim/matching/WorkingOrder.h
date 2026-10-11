#pragma once

#include <optional>

#include "model/domain/Identifier.h"
#include "model/domain/Price.h"
#include "model/domain/Quantity.h"
#include "model/order/OrderSide.h"
#include "model/order/OrderType.h"
#include "model/order/TimeInForce.h"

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
        // What stands ahead of it at its price, while it rests: what the price showed when it
        // came there, less what has traded there since. The matcher's to keep; unknown until
        // the market has shown its price.
        std::optional<Quantity<>> ahead{};
    };
}
