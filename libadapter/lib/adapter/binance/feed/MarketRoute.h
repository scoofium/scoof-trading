#pragma once

#include <cstdint>

namespace scoof::adapter::binance {
    // Which of Binance's routes a market stream is on, each a connection of its own: the public
    // one carries the books (their best levels and their changes), the market one the rest
    // (trades, mark prices and funding, klines, liquidations).
    enum class MarketRoute: std::uint8_t {
        Public,
        Market,
    };
}
