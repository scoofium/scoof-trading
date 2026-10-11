#pragma once

#include <cstdint>

#include "tools/decimal/DynamicPrecision.h"
#include "tools/decimal/Fixed.h"
#include "tools/decimal/FixedValue.h"

namespace scoof {
    struct QuantityTag;

    // An amount of an instrument, never negative. Quantities add, subtract, compare, and scale
    // and divide by counts (a lot size times a number of lots); times a Price they make Money.
    // The rules are Fixed's.
    template<std::uint8_t P = DYNAMIC_PRECISION>
    using Quantity = Fixed<P, FixedValue, QuantityTag>;
}
