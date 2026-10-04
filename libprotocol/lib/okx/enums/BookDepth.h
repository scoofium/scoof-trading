#pragma once

#include <cstdint>

namespace scoof::okx {
    // The order book channels, by how much of the book they send and how often.
    enum class BookDepth: std::uint8_t {
        Bbo,          // "bbo-tbt": best bid and ask, a snapshot on every change
        Books5,       // "books5": 5 levels, a snapshot every 100 ms while the book changes
        Books,        // "books": 400 levels, a snapshot then updates every 100 ms
        Books50L2Tbt, // "books50-l2-tbt": 50 levels, a snapshot then an update per change; VIP, after login
        BooksL2Tbt,   // "books-l2-tbt": 400 levels, likewise; VIP, after login
    };
}
