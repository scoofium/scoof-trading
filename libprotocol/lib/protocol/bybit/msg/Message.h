#pragma once

#include <variant>

#include "protocol/bybit/OpResponse.h"
#include "protocol/bybit/msg/Execution.h"
#include "protocol/bybit/msg/Kline.h"
#include "protocol/bybit/msg/KlineUpdate.h"
#include "protocol/bybit/msg/Order.h"
#include "protocol/bybit/msg/OrderBookUpdate.h"
#include "protocol/bybit/msg/Position.h"
#include "protocol/bybit/msg/PublicTrade.h"
#include "protocol/bybit/msg/PublicTrades.h"
#include "protocol/bybit/msg/Ticker.h"
#include "protocol/bybit/msg/Wallet.h"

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
