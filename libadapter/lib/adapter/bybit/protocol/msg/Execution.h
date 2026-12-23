#pragma once

#include <chrono>
#include <optional>
#include <string>

#include "adapter/bybit/protocol/PrivateUpdate.h"
#include "adapter/bybit/protocol/enums/Category.h"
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

        std::optional<std::string> exec_type; // e.g. "Trade", "Funding", "BustTrade"
        std::optional<protocol::Decimal> exec_fee;
        std::optional<protocol::Decimal> fee_rate;
    };

    using ExecutionUpdate = PrivateUpdate<Execution>;
}
