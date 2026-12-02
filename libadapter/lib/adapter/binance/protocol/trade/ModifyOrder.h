#pragma once

#include <string_view>

#include "adapter/binance/protocol/enums/Side.h"
#include "tools/protocol/DecimalText.h"

namespace scoof::binance {
    // New terms for an open limit order: PUT /fapi/v1/order. Binance modifies only limit
    // orders, and takes the quantity and the price both, with the order's side; the quantity
    // is the order's whole, what has filled included, and one no more than has filled cancels
    // it.
    struct ModifyOrder final {
        std::string_view symbol;
        std::string_view orig_client_order_id;
        Side side = Side::Buy;
        protocol::Decimal quantity{0, 0};
        protocol::Decimal price{0, 0};
    };
}
