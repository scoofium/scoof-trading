#pragma once

#include <chrono>

#include "scoof/strategy/LiquidationRule.h"

namespace scoof::strategies {
    // How an AbsorptionFollow reads the flow, and how long it stays.
    struct AbsorptionTerms final {
        std::chrono::milliseconds window{10'000}; // the flow counted
        double ratio = 3.0;                       // a level absorbs once it took this many times what it showed
        double kept = 0.5;                        // and kept at least this share of it
        std::chrono::milliseconds hold{60'000};   // how long a position is held, if its level does
        // Whether liquidations within the window decide which levels are followed. Venues push a
        // sample of them, and of contracts only: required of a pair, none ever comes.
        LiquidationRule liquidations = LiquidationRule::Ignore;
    };
}
