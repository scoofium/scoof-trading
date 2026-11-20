#pragma once

#include <optional>
#include <string_view>

#include "adapter/bybit/protocol/enums/Category.h"
#include "tools/protocol/DecimalText.h"

namespace scoof::bybit {
    // New terms for an open order, those given: POST /v5/order/amend. The new qty is the order's
    // whole, what has filled included.
    struct AmendOrder final {
        Category category = Category::Linear;
        std::string_view symbol;
        std::string_view order_link_id;
        std::optional<protocol::Decimal> qty{};
        std::optional<protocol::Decimal> price{};
        std::optional<protocol::Decimal> trigger_price{};
    };
}
