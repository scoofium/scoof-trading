#pragma once

#include <cstdint>

#include "sim/matching/TouchFill.h"

namespace scoof::sim {
    // How the matcher fills where the data leaves it a choice.
    struct MatchingOptions final {
        // When a resting limit order fills on a trade at its price, as well as on one through it.
        TouchFill touch = TouchFill::Never;
        // Ticks a market order pays beyond the top of the book, for the levels its size would
        // take: the book is not known past the top. A marketable limit order pays them too, up
        // to its price.
        std::uint32_t slippage_ticks = 0;
    };
}
