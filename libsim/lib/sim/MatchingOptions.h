#pragma once

#include <cstdint>

namespace scoof::sim {
    // How the matcher fills where the data leaves it a choice.
    struct MatchingOptions final {
        // Whether a resting limit order fills on a trade at its price, as well as on one through
        // it; up to the trade's size. Off by default: a trade at the price says nothing of where
        // the order stood in the queue.
        bool fill_on_touch = false;
        // Ticks a market order pays beyond the top of the book, for the levels its size would
        // take: the book is not known past the top. A marketable limit order pays them too, up
        // to its price.
        std::uint32_t slippage_ticks = 0;
    };
}
