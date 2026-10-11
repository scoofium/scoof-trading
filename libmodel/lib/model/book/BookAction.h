#pragma once

#include <cstdint>

namespace scoof {
    // What an OrderBookDelta does to a book.
    enum class BookAction: std::uint8_t {
        Add,    // a level appears
        Update, // a level's size changes
        Delete, // a level goes
        Clear,  // every level of both sides goes
    };
}
