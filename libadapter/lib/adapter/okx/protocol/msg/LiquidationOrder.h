#pragma once

#include <chrono>
#include <optional>
#include <string>
#include <vector>

#include "adapter/okx/protocol/enums/InstType.h"
#include "adapter/okx/protocol/enums/PositionSide.h"
#include "adapter/okx/protocol/enums/Side.h"
#include "adapter/okx/protocol/msg/Push.h"
#include "tools/protocol/DecimalText.h"

namespace scoof::okx {
    // One position OKX liquidated, of a LiquidationOrder. Of swaps and futures, the size is in
    // contracts. OKX leaves fields empty in some pushes of margin, which are then absent.
    struct LiquidationDetail final {
        std::optional<protocol::Decimal> bk_loss;  // the loss past the margin; rounded to fit, as it is a valuation
        std::optional<protocol::Decimal> bk_px;    // the bankruptcy price
        std::string ccy;                           // of margin, the currency liquidated
        std::optional<PositionSide> pos_side;      // long or short in long/short mode, net in one-way mode
        std::optional<Side> side;                  // of the order that closes it: sell for a long
        protocol::Decimal sz{0, 0};
        std::chrono::milliseconds ts{};
    };

    // An instrument's liquidations, from channel "liquidation-orders", which covers every
    // instrument of one type.
    struct LiquidationOrder final {
        std::vector<LiquidationDetail> details;
        std::string inst_family;
        std::string inst_id;
        InstType inst_type = InstType::Swap;
        std::string uly;
    };

    using LiquidationUpdate = Push<LiquidationOrder>;
}
