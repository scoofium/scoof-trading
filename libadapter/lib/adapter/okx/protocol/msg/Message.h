#pragma once

#include <variant>

#include "adapter/okx/protocol/msg/Account.h"
#include "adapter/okx/protocol/msg/BookUpdate.h"
#include "adapter/okx/protocol/msg/Candle.h"
#include "adapter/okx/protocol/msg/CandleUpdate.h"
#include "adapter/okx/protocol/msg/Event.h"
#include "adapter/okx/protocol/msg/FundingRate.h"
#include "adapter/okx/protocol/msg/LiquidationOrder.h"
#include "adapter/okx/protocol/msg/Order.h"
#include "adapter/okx/protocol/msg/Pong.h"
#include "adapter/okx/protocol/msg/Position.h"
#include "adapter/okx/protocol/msg/Ticker.h"
#include "adapter/okx/protocol/msg/Trade.h"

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
