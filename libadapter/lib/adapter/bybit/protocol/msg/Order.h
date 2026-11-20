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
    // field that does not apply, such as the average price before any fill; those are absent.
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
        std::optional<protocol::Decimal> avg_price;
        std::optional<protocol::Decimal> leaves_qty;
        std::optional<protocol::Decimal> cum_exec_qty;
        std::optional<protocol::Decimal> cum_exec_value;
        std::optional<protocol::Decimal> cum_exec_fee;
        std::optional<protocol::Decimal> trigger_price;
        bool reduce_only = false;
        int position_idx = 0; // 0 one-way; 1 buy side and 2 sell side of hedge mode
        std::string cancel_type;    // e.g. "CancelByUser", "UNKNOWN"
        std::string reject_reason;  // "EC_NoError" unless rejected
        std::string stop_order_type; // empty for an ordinary order
        std::chrono::milliseconds created_time{};
        std::chrono::milliseconds updated_time{};
    };

    using OrderUpdate = PrivateUpdate<Order>;
}
