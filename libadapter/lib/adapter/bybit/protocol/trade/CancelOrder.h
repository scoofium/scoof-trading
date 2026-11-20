#pragma once

#include <string_view>

#include "adapter/bybit/protocol/enums/Category.h"

namespace scoof::bybit {
    // POST /v5/order/cancel, of the order of `order_link_id`, or of `order_id`, Bybit's, for one
    // placed without a link id.
    struct CancelOrder final {
        Category category = Category::Linear;
        std::string_view symbol;
        std::string_view order_link_id{};
        std::string_view order_id{};
    };
}
