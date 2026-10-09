#pragma once

#include <string>
#include <vector>

#include "bybit/enums/Category.h"
#include "bybit/msg/Execution.h"
#include "bybit/msg/Order.h"
#include "bybit/msg/Position.h"

namespace scoof::bybit {
    // A page of an account's orders of one category, from GET /v5/order/realtime or
    // /v5/order/history: each as the "order" topic sends it.
    struct OrdersPage final {
        Category category = Category::Linear;
        std::vector<Order> orders;
        std::string next_page_cursor; // empty on the last page
    };

    // A page of an account's executions of one category, from GET /v5/execution/list: each as
    // the "execution" topic sends it.
    struct ExecutionsPage final {
        Category category = Category::Linear;
        std::vector<Execution> executions;
        std::string next_page_cursor; // empty on the last page
    };

    // A page of an account's positions of one category, from GET /v5/position/list: each as the
    // "position" topic sends it.
    struct PositionsPage final {
        Category category = Category::Linear;
        std::vector<Position> positions;
        std::string next_page_cursor; // empty on the last page
    };
}
