#pragma once

#include <chrono>
#include <optional>
#include <string>

#include "adapter/okx/protocol/enums/InstType.h"
#include "adapter/okx/protocol/enums/PositionSide.h"
#include "adapter/okx/protocol/msg/Push.h"
#include "tools/protocol/DecimalText.h"

namespace scoof::okx {
    // A position as of a change to it, from channel "positions".
    struct Position final {
        InstType inst_type = InstType::Swap;
        std::string inst_id;
        PositionSide pos_side = PositionSide::Net;
        protocol::Decimal pos{0, 0}; // in contracts; negative short in net mode
        std::optional<protocol::Decimal> avg_price;
        std::optional<protocol::Decimal> mark_price;
        std::optional<protocol::Decimal> liq_price;
        std::optional<protocol::Decimal> upl;
        std::chrono::milliseconds updated_time{};
    };

    using PositionUpdate = Push<Position>;
}
