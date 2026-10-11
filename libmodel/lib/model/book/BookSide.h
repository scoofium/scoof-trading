#pragma once

#include <cstdint>

namespace scoof {
    // A side of an order book: the bids, offers to buy, or the asks, offers to sell.
    enum class BookSide: std::uint8_t {
        Bid,
        Ask,
    };
}
