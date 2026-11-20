#pragma once

#include <chrono>
#include <cstdint>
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
        std::optional<protocol::Decimal> position_value;
        std::optional<protocol::Decimal> leverage;
        std::optional<protocol::Decimal> liq_price;
        std::optional<protocol::Decimal> bust_price;
        std::optional<protocol::Decimal> position_im;
        std::optional<protocol::Decimal> position_mm;
        std::optional<protocol::Decimal> take_profit;
        std::optional<protocol::Decimal> stop_loss;
        std::optional<protocol::Decimal> unrealised_pnl;
        std::optional<protocol::Decimal> cur_realised_pnl;
        std::optional<protocol::Decimal> cum_realised_pnl;
        std::string position_status; // "Normal", "Liq" or "Adl"
        std::optional<std::chrono::milliseconds> created_time;
        std::optional<std::chrono::milliseconds> updated_time;
        std::uint64_t seq = 0; // 0 if absent
    };

    using PositionUpdate = PrivateUpdate<Position>;
}
