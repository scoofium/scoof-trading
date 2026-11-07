#pragma once

#include <cstdint>

namespace scoof::adapter {
    // What a venue's market feed has seen, for monitoring: data it could not use is counted, not
    // reported.
    struct MarketFeedStats final {
        std::uint64_t messages = 0;      // frames received on every stream
        std::uint64_t quotes = 0;
        std::uint64_t trades = 0;
        std::uint64_t bars = 0;
        std::uint64_t books = 0;         // order book updates, snapshots among them
        std::uint64_t book_resyncs = 0;  // books found out of sync, and subscribed to again
        std::uint64_t funding_rates = 0;
        std::uint64_t liquidations = 0;
        std::uint64_t unreadable = 0;    // frames the parser rejected
        std::uint64_t unconvertible = 0; // data of an instrument not loaded, or that does not fit it
        std::uint64_t rejected = 0;      // requests the venue refused
        std::uint64_t refused_topics = 0; // topics the venue does not have, no longer subscribed to
        std::uint64_t disconnects = 0;
    };
}
