#pragma once

#include <variant>

#include "bybit/msg/BybitExecution.h"
#include "bybit/msg/BybitKline.h"
#include "bybit/BybitOpResponse.h"
#include "bybit/msg/BybitOrder.h"
#include "bybit/msg/BybitOrderBook.h"
#include "bybit/msg/BybitPosition.h"
#include "bybit/msg/BybitPublicTrade.h"
#include "bybit/msg/BybitTicker.h"
#include "bybit/msg/BybitWallet.h"

namespace scoof::bybit {
    // Anything BybitParser reads from the public and private WebSocket streams.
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
