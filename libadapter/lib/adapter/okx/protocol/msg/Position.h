#pragma once

#include <chrono>
#include <optional>
#include <string>

#include "adapter/okx/protocol/enums/InstType.h"
#include "adapter/okx/protocol/enums/MarginMode.h"
#include "adapter/okx/protocol/enums/PositionSide.h"
#include "adapter/okx/protocol/msg/Push.h"
#include "tools/protocol/DecimalText.h"

namespace scoof::okx {
    // A position as of a change to it, from channel "positions".
    struct Position final {
        InstType inst_type = InstType::Swap;
        std::string inst_id;
        std::string pos_id;
        PositionSide pos_side = PositionSide::Net;
        MarginMode margin_mode = MarginMode::Cross;
        protocol::Decimal pos{0, 0}; // in contracts; negative short in net mode
        std::string ccy;             // the margin currency
        std::optional<protocol::Decimal> available_pos;
        std::optional<protocol::Decimal> avg_price;
        std::optional<protocol::Decimal> mark_price;
        std::optional<protocol::Decimal> liq_price;
        std::optional<protocol::Decimal> leverage;
        std::optional<protocol::Decimal> margin; // isolated margin
        std::optional<protocol::Decimal> imr;    // cross initial margin
        std::optional<protocol::Decimal> mmr;
        std::optional<protocol::Decimal> margin_ratio;
        std::optional<protocol::Decimal> upl;
        std::optional<protocol::Decimal> upl_ratio;
        std::optional<protocol::Decimal> notional_usd;
        std::chrono::milliseconds created_time{};
        std::chrono::milliseconds updated_time{};
    };

    using PositionUpdate = Push<Position>;
}
