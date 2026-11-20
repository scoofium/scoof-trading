#pragma once

#include <optional>
#include <string_view>

#include "adapter/okx/protocol/enums/OrderType.h"
#include "adapter/okx/protocol/enums/Side.h"
#include "adapter/okx/protocol/enums/TargetCurrency.h"
#include "adapter/okx/protocol/enums/TradeMode.h"
#include "tools/protocol/DecimalText.h"

namespace scoof::okx {
    // A new order: POST /api/v5/trade/order. Sizes are OKX's: contracts for swaps and futures,
    // the base currency for spot, but the quote currency for a spot market buy unless
    // `target_currency` says otherwise.
    struct PlaceOrder final {
        std::string_view inst_id;
        TradeMode td_mode = TradeMode::Cash;
        std::string_view cl_ord_id{}; // up to 32 letters and digits; may be empty
        Side side = Side::Buy;
        OrderType ord_type = OrderType::Limit;
        protocol::Decimal size{0, 0};
        std::optional<protocol::Decimal> price{}; // every type but market and optimal_limit_ioc
        bool reduce_only = false;
        std::optional<TargetCurrency> target_currency{}; // spot market orders only
    };
}
