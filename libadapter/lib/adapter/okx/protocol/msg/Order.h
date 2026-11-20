#pragma once

#include <chrono>
#include <optional>
#include <string>

#include "adapter/okx/protocol/enums/InstType.h"
#include "adapter/okx/protocol/enums/OrderState.h"
#include "adapter/okx/protocol/enums/OrderType.h"
#include "adapter/okx/protocol/enums/PositionSide.h"
#include "adapter/okx/protocol/enums/Side.h"
#include "adapter/okx/protocol/enums/TradeMode.h"
#include "adapter/okx/protocol/msg/Push.h"
#include "tools/protocol/DecimalText.h"

namespace scoof::okx {
    // An order as of a change to it, from channel "orders". A push that comes from a fill has
    // the fill's fields too; OKX sends no separate execution for it. Fields that do not apply,
    // such as the price of a market order, are absent.
    struct Order final {
        InstType inst_type = InstType::Spot;
        std::string inst_id;
        std::string ord_id;
        std::string cl_ord_id; // the client's id; may be empty
        std::optional<protocol::Decimal> price;
        protocol::Decimal size{0, 0};
        OrderType ord_type = OrderType::Limit;
        Side side = Side::Buy;
        std::optional<PositionSide> pos_side; // absent for spot
        TradeMode td_mode = TradeMode::Cash;
        OrderState state = OrderState::Live;
        protocol::Decimal acc_fill_size{0, 0};
        std::optional<protocol::Decimal> avg_price;

        // The fill this push reports, if any.
        std::string trade_id;
        std::optional<protocol::Decimal> fill_price;
        std::optional<protocol::Decimal> fill_size;
        std::optional<protocol::Decimal> fill_fee; // negative when charged, positive as a rebate
        std::string fill_fee_ccy;
        std::optional<std::chrono::milliseconds> fill_time;
        std::string exec_type; // "T" taker, "M" maker; empty without a fill

        std::optional<protocol::Decimal> fee; // all fills', negative when charged
        std::string fee_ccy;
        std::optional<protocol::Decimal> pnl;
        std::optional<protocol::Decimal> leverage;
        bool reduce_only = false;
        std::chrono::milliseconds created_time{};
        std::chrono::milliseconds updated_time{};
    };

    using OrderUpdate = Push<Order>;
}
