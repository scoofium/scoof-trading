#pragma once

#include <chrono>
#include <string>

#include "adapter/okx/protocol/enums/Side.h"
#include "adapter/okx/protocol/msg/Push.h"
#include "tools/protocol/DecimalText.h"

namespace scoof::okx {
    // A trade, from channel "trades", which may merge the fills of one taker order into one
    // trade, or "trades-all", which does not.
    struct Trade final {
        std::string inst_id;
        std::string trade_id; // of the first trade, when merged
        protocol::Decimal price{0, 0};
        protocol::Decimal size{0, 0};
        Side side = Side::Buy; // the taker's
        std::chrono::milliseconds ts{};
    };

    using TradeUpdate = Push<Trade>;
}
