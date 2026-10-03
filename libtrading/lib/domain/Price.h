#pragma once

#include <cstdint>

#include "decimal/DynamicPrecision.h"
#include "SignedDecimal.h"

namespace scoof {
    struct PriceTag;

    // A price, signed: spreads, price changes and some instruments (calendar spreads, oil
    // futures in April 2020) go below zero. Prices add, subtract, compare, and scale and divide
    // by counts (a tick size times a number of ticks, a mid price); times a Quantity they make
    // Money. See SignedDecimal for the rules.
    template<std::uint8_t P = DYNAMIC_PRECISION>
    using Price = SignedDecimal<PriceTag, P>;
}
