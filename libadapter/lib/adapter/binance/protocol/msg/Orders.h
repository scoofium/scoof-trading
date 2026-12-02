#pragma once

#include <vector>

#include "adapter/binance/protocol/msg/Order.h"

namespace scoof::binance {
    // GET /fapi/v1/openOrders.
    struct Orders final {
        std::vector<Order> orders;
    };
}
