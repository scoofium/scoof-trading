#pragma once

#include <functional>

#include "order/Order.h"
#include "order/event/OrderEvent.h"
#include "position/Position.h"

namespace scoof {
    // What an owner of orders, a strategy, is told of them: each event an order took, with the
    // order as it is after it, and each position its fills moved.
    struct OrderListener final {
        std::function<void(const Order& order, const OrderEvent& event)> on_event{};
        std::function<void(const Position& position)> on_position{};
    };
}
