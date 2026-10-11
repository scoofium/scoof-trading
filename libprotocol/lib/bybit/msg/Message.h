#pragma once

#include <variant>

#include "bybit/msg/Execution.h"
#include "bybit/msg/Kline.h"
#include "bybit/OpResponse.h"
#include "bybit/msg/KlineUpdate.h"
#include "bybit/msg/Order.h"
#include "bybit/msg/OrderBookUpdate.h"
#include "bybit/msg/Position.h"
#include "bybit/msg/PublicTrade.h"
#include "bybit/msg/PublicTrades.h"
#include "bybit/msg/Ticker.h"
#include "bybit/msg/Wallet.h"

namespace scoof::bybit {
    // Anything WSParser reads from the public and private WebSocket streams.
    using Message = std::variant<
        OpResponse,
        OrderBookUpdate,
        PublicTrades,
        Ticker,
        KlineUpdate,
        OrderUpdate,
        ExecutionUpdate,
        PositionUpdate,
        WalletUpdate>;
}
