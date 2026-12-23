#pragma once

#include <chrono>
#include <optional>
#include <string>

#include "adapter/bybit/protocol/PrivateUpdate.h"
#include "adapter/bybit/protocol/enums/Category.h"
#include "adapter/bybit/protocol/enums/OrderStatus.h"
#include "adapter/bybit/protocol/enums/OrderType.h"
#include "adapter/bybit/protocol/enums/Side.h"
#include "adapter/bybit/protocol/enums/TimeInForce.h"
#include "tools/protocol/DecimalText.h"

namespace scoof::bybit {
    // An order as of a change to it, from topic "order". Bybit sends an empty string for a
    // field that does not apply; those are absent.
    struct Order final {
        Category category = Category::Linear;
        std::string symbol;
        std::string order_id;
        std::string order_link_id; // the client's id; may be empty
        Side side = Side::Buy;
        OrderType order_type = OrderType::Limit;
        TimeInForce time_in_force = TimeInForce::GTC;
        OrderStatus status = OrderStatus::New;
        std::optional<protocol::Decimal> price; // zero for market orders
        protocol::Decimal qty{0, 0};
        std::optional<protocol::Decimal> cum_exec_qty;
        std::optional<protocol::Decimal> trigger_price;
        bool reduce_only = false;
        std::string reject_reason; // "EC_NoError" unless rejected
        std::chrono::milliseconds created_time{};
        std::chrono::milliseconds updated_time{};
    };

    using OrderUpdate = PrivateUpdate<Order>;
}
