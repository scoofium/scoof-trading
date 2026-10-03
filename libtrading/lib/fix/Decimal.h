#pragma once

#include <cstdint>

#include "decimal/FixedRaw.h"

namespace scoof::fix {
    // A decimal given as an integer count of 10^-precision units: {12345, 2} is 123.45.
    struct Decimal final {
        std::uint64_t magnitude;
        FixedPrecision precision;
        bool negative = false;
    };
}
