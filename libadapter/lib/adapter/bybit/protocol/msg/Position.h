#pragma once

#include <chrono>
#include <optional>
#include <string>

#include "adapter/bybit/protocol/PrivateUpdate.h"
#include "adapter/bybit/protocol/enums/Category.h"
#include "adapter/bybit/protocol/enums/Side.h"
#include "tools/protocol/DecimalText.h"

namespace scoof::bybit {
    // A position as of a change to it, from topic "position".
    struct Position final {
        Category category = Category::Linear;
        std::string symbol;
        std::optional<Side> side; // absent when the position is empty
        protocol::Decimal size{0, 0};
        int position_idx = 0;
        std::optional<protocol::Decimal> entry_price;
        std::optional<protocol::Decimal> mark_price;
        std::optional<protocol::Decimal> liq_price;
        std::optional<protocol::Decimal> unrealised_pnl;
        std::optional<protocol::Decimal> cum_realised_pnl;
        std::optional<std::chrono::milliseconds> updated_time;
    };

    using PositionUpdate = PrivateUpdate<Position>;
}
