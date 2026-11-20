#pragma once

#include <variant>

#include "adapter/bybit/protocol/OpResponse.h"
#include "adapter/bybit/protocol/msg/Execution.h"
#include "adapter/bybit/protocol/msg/KlineUpdate.h"
#include "adapter/bybit/protocol/msg/Liquidations.h"
#include "adapter/bybit/protocol/msg/Order.h"
#include "adapter/bybit/protocol/msg/OrderBookUpdate.h"
#include "adapter/bybit/protocol/msg/Position.h"
#include "adapter/bybit/protocol/msg/PublicTrades.h"
#include "adapter/bybit/protocol/msg/Ticker.h"
#include "adapter/bybit/protocol/msg/Wallet.h"

namespace scoof::bybit {
    // Anything WSParser reads from the public and private WebSocket streams.
    using Message = std::variant<
        OpResponse,
        OrderBookUpdate,
        PublicTrades,
        Ticker,
        KlineUpdate,
        Liquidations,
        OrderUpdate,
        ExecutionUpdate,
        PositionUpdate,
        WalletUpdate>;
}
