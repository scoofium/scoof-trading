#pragma once

#include <cstdint>

namespace scoof::adapter::okx {
    // OKX's streams of market data, which serve different channels.
    enum class StreamKind: std::uint8_t {
        Public,   // best bids and asks
        Business, // trades and candles
    };
}
