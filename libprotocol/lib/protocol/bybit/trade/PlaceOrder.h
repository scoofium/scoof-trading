#pragma once

#include <optional>
#include <string_view>

#include "protocol/bybit/enums/Category.h"
#include "protocol/bybit/enums/MarketUnit.h"
#include "protocol/bybit/enums/OrderType.h"
#include "protocol/bybit/enums/Side.h"
#include "protocol/bybit/enums/TimeInForce.h"
#include "protocol/bybit/enums/TriggerDirection.h"
#include "protocol/common/DecimalText.h"

namespace scoof::bybit {
    // A new order: POST /v5/order/create. Quantities are Bybit's: the base coin for spot and
    // linear contracts, contracts (the quote coin) for inverse ones, but the quote coin for a
    // spot market buy unless `market_unit` says otherwise. A conditional order has a trigger
    // price and, for linear and inverse contracts, a trigger direction.
    struct PlaceOrder final {
        Category category = Category::Linear;
        std::string_view symbol;
        Side side = Side::Buy;
        OrderType order_type = OrderType::Limit;
        protocol::Decimal qty{0, 0};
        std::optional<protocol::Decimal> price{}; // limit orders
        std::optional<TriggerDirection> trigger_direction{};
        std::optional<protocol::Decimal> trigger_price{};
        std::optional<TimeInForce> time_in_force{}; // Bybit's default: GTC, but IOC for market orders
        std::string_view order_link_id{};            // up to 36 letters, digits, '-' and '_'; may be empty
        bool reduce_only = false;
        std::optional<MarketUnit> market_unit{}; // spot market orders only
    };
}
