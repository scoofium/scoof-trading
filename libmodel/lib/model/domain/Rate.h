#pragma once

#include "tools/decimal/Fixed.h"
#include "tools/decimal/FixedValue.h"

namespace scoof {
    struct RateTag;

    // A ratio, signed: a funding rate, as 0.0001 for 0.01%, which goes below zero when shorts
    // pay longs. Rates add, subtract, compare, and scale and divide by counts. The rules are
    // Fixed's.
    using Rate = Fixed<SignedFixedValue, RateTag>;
}
