#pragma once

#include <variant>

#include "adapter/binance/protocol/msg/AccountUpdate.h"
#include "adapter/binance/protocol/msg/AggTrade.h"
#include "adapter/binance/protocol/msg/BookTicker.h"
#include "adapter/binance/protocol/msg/DepthUpdate.h"
#include "adapter/binance/protocol/msg/ForceOrder.h"
#include "adapter/binance/protocol/msg/KlineUpdate.h"
#include "adapter/binance/protocol/msg/ListenKeyExpired.h"
#include "adapter/binance/protocol/msg/MarkPrice.h"
#include "adapter/binance/protocol/msg/OrderUpdate.h"
#include "adapter/binance/protocol/msg/OtherEvent.h"
#include "adapter/binance/protocol/msg/StreamResponse.h"

namespace scoof::binance {
    // Anything WSParser reads from the market streams and the user data stream.
    using Message = std::variant<
        StreamResponse,
        AggTrade,
        BookTicker,
        DepthUpdate,
        MarkPrice,
        ForceOrder,
        KlineUpdate,
        OrderUpdate,
        AccountUpdate,
        ListenKeyExpired,
        OtherEvent>;
}
