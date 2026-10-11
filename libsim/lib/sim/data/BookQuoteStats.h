#pragma once

#include <cstdint>

namespace scoof::sim {
    // What a BookQuoteSource has made of the updates it read, for monitoring.
    struct BookQuoteStats final {
        std::uint64_t updates = 0; // book updates given on
        std::uint64_t quotes = 0;  // quotes made of them: one each time the top of the book changed
        std::uint64_t refused = 0; // updates a book refused, as out of turn; given on all the same
        std::uint64_t crossed = 0; // times the top changed to a crossed book, which makes no quote
    };
}
