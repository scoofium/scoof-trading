#pragma once

#include <chrono>
#include <cstdint>
#include <string>

#include "adapter/okx/protocol/enums/Side.h"
#include "adapter/okx/protocol/msg/Push.h"
#include "tools/protocol/DecimalText.h"

namespace scoof::okx {
    // A trade, from channel "trades", which may merge the fills of one taker order into one
    // trade (see count), or "trades-all", which does not.
    struct Trade final {
        std::string inst_id;
        std::string trade_id; // of the first trade, when merged
        protocol::Decimal price{0, 0};
        protocol::Decimal size{0, 0};
        Side side = Side::Buy; // the taker's
        std::chrono::milliseconds ts{};
        std::uint64_t count = 1; // trades merged into this one; 1 if absent
    };

    using TradeUpdate = Push<Trade>;
}
