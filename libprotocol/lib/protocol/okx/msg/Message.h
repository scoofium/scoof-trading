#pragma once

#include <variant>

#include "protocol/okx/msg/Account.h"
#include "protocol/okx/msg/BookUpdate.h"
#include "protocol/okx/msg/Candle.h"
#include "protocol/okx/msg/CandleUpdate.h"
#include "protocol/okx/msg/Event.h"
#include "protocol/okx/msg/FundingRate.h"
#include "protocol/okx/msg/LiquidationOrder.h"
#include "protocol/okx/msg/Order.h"
#include "protocol/okx/msg/Pong.h"
#include "protocol/okx/msg/Position.h"
#include "protocol/okx/msg/Ticker.h"
#include "protocol/okx/msg/Trade.h"

namespace scoof::okx {
    // Anything WSParser reads from OKX's public, business and private WebSocket streams.
    using Message = std::variant<
        Event,
        Pong,
        TickerUpdate,
        TradeUpdate,
        BookUpdate,
        CandleUpdate,
        FundingRateUpdate,
        LiquidationUpdate,
        OrderUpdate,
        AccountUpdate,
        PositionUpdate>;
}
