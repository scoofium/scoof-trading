#pragma once

#include <optional>
#include <string_view>

#include "adapter/binance/protocol/enums/OrderType.h"
#include "adapter/binance/protocol/enums/Side.h"
#include "adapter/binance/protocol/enums/TimeInForce.h"
#include "tools/protocol/DecimalText.h"

namespace scoof::binance {
    // A new order: POST /fapi/v1/order, in one-way mode, its position side Binance's default,
    // BOTH. Quantities are in the base asset. A limit order needs a price and a time in force;
    // a STOP or TAKE_PROFIT a price and a stop price, a STOP_MARKET or TAKE_PROFIT_MARKET a
    // stop price alone. Binance answers with the order acknowledged (ACK), its fate following
    // on the user data stream.
    struct PlaceOrder final {
        std::string_view symbol;
        Side side = Side::Buy;
        OrderType type = OrderType::Limit;
        protocol::Decimal quantity{0, 0};
        std::optional<protocol::Decimal> price{};
        std::optional<protocol::Decimal> stop_price{};
        std::optional<TimeInForce> time_in_force{};
        std::string_view new_client_order_id{}; // 1 to 36 of letters, digits and ".:/_-"; Binance makes one if empty
        bool reduce_only = false;
    };
}
