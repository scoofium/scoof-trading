#pragma once

#include <cstdint>

namespace scoof {
    // A side of an order book: the bids, offers to buy, or the asks, offers to sell.
    enum class BookSide: std::uint8_t {
        Bid,
        Ask,
    };

    // What an OrderBookDelta does to a book.
    enum class BookAction: std::uint8_t {
        Add,    // a level appears
        Update, // a level's size changes
        Delete, // a level goes
        Clear,  // every level of both sides goes
    };
}
