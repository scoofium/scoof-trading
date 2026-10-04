#pragma once

#include <variant>

#include "bybit/msg/BybitExecution.h"
#include "bybit/msg/BybitKline.h"
#include "bybit/msg/BybitOpResponse.h"
#include "bybit/msg/BybitOrder.h"
#include "bybit/BybitOrderBook.h"
#include "bybit/BybitPosition.h"
#include "bybit/BybitPublicTrade.h"
#include "bybit/BybitTicker.h"
#include "bybit/BybitWallet.h"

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
