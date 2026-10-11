#pragma once

#include <variant>

#include "okx/msg/Account.h"
#include "okx/msg/BookUpdate.h"
#include "okx/msg/Candle.h"
#include "okx/msg/CandleUpdate.h"
#include "okx/msg/Event.h"
#include "okx/msg/Order.h"
#include "okx/msg/Pong.h"
#include "okx/msg/Position.h"
#include "okx/msg/Ticker.h"
#include "okx/msg/Trade.h"

namespace scoof::okx {
    // Anything WSParser reads from OKX's public, business and private WebSocket streams.
    using Message = std::variant<
        Event,
        Pong,
        TickerUpdate,
        TradeUpdate,
        BookUpdate,
        CandleUpdate,
        OrderUpdate,
        AccountUpdate,
        PositionUpdate>;
}
