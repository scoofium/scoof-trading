#pragma once

#include <chrono>
#include <cstdint>
#include <optional>
#include <string>

#include "adapter/bybit/protocol/PrivateUpdate.h"
#include "adapter/bybit/protocol/enums/Category.h"
#include "adapter/bybit/protocol/enums/OrderType.h"
#include "adapter/bybit/protocol/enums/Side.h"
#include "tools/protocol/DecimalText.h"

namespace scoof::bybit {
    // A fill, or a funding or other settlement, from topic "execution". Topic
    // "execution.fast" sends only the fields that are not optional here.
    struct Execution final {
        Category category = Category::Linear;
        std::string symbol;
        std::string exec_id;
        std::string order_id;
        std::string order_link_id;
        Side side = Side::Buy;
        protocol::Decimal exec_price{0, 0};
        protocol::Decimal exec_qty{0, 0};
        bool is_maker = false;
        std::chrono::milliseconds exec_time{};
        std::uint64_t seq = 0; // 0 if absent

        std::optional<std::string> exec_type; // e.g. "Trade", "Funding", "BustTrade"
        std::optional<protocol::Decimal> exec_value;
        std::optional<protocol::Decimal> exec_fee;
        std::optional<protocol::Decimal> fee_rate;
        std::optional<protocol::Decimal> exec_pnl;
        std::optional<protocol::Decimal> order_price;
        std::optional<protocol::Decimal> order_qty;
        std::optional<protocol::Decimal> leaves_qty;
        std::optional<protocol::Decimal> closed_size;
        std::optional<protocol::Decimal> mark_price;
        std::optional<protocol::Decimal> index_price;
        std::optional<OrderType> order_type;
    };

    using ExecutionUpdate = PrivateUpdate<Execution>;
}
