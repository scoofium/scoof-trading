#pragma once

#include <string>
#include <vector>

#include "adapter/bybit/protocol/enums/Category.h"
#include "adapter/bybit/protocol/msg/Order.h"

namespace scoof::bybit {
    // A page of an account's orders of one category, from GET /v5/order/realtime or
    // /v5/order/history: each as the "order" topic sends it.
    struct OrdersPage final {
        Category category = Category::Linear;
        std::vector<Order> orders;
        std::string next_page_cursor; // empty on the last page
    };
}
