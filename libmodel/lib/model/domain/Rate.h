#pragma once

#include <cstdint>

#include "tools/decimal/DynamicPrecision.h"
#include "tools/decimal/Fixed.h"
#include "tools/decimal/FixedValue.h"

namespace scoof {
    struct RateTag;

    // A ratio, signed: a funding rate, as 0.0001 for 0.01%, which goes below zero when shorts
    // pay longs. Rates add, subtract, compare, and scale and divide by counts. The rules are
    // Fixed's.
    template<std::uint8_t P = DYNAMIC_PRECISION>
    using Rate = Fixed<P, SignedFixedValue, RateTag>;
}
