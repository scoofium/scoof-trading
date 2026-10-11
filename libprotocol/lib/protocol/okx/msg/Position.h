#pragma once

#include <chrono>
#include <optional>
#include <string>

#include "protocol/common/DecimalText.h"
#include "protocol/okx/enums/InstType.h"
#include "protocol/okx/enums/MarginMode.h"
#include "protocol/okx/enums/PositionSide.h"
#include "protocol/okx/msg/Push.h"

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
