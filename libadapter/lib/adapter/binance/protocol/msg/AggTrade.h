#pragma once

#include <chrono>
#include <cstdint>
#include <string>

#include "tools/protocol/DecimalText.h"

namespace scoof::binance {
    // A trade as Binance aggregates the fills of one taker order at one price, within 100 ms:
    // a push of "<symbol>@aggTrade", or one of GET /fapi/v1/aggTrades, which has neither the
    // symbol nor the event time. USDⓈ-M futures stream no single trades.
    struct AggTrade final {
        std::chrono::milliseconds event_time{}; // of the push; 0 over REST
        std::string symbol;                     // empty over REST
        std::uint64_t id = 0;                   // the aggregate's
        protocol::Decimal price{0, 0};
        protocol::Decimal quantity{0, 0}; // of all the fills, those of RPI orders included
        std::uint64_t first_trade_id = 0;
        std::uint64_t last_trade_id = 0;
        std::chrono::milliseconds time{}; // of the trade
        bool buyer_maker = false;         // the buyer made, so the seller took: a sell
    };
}
