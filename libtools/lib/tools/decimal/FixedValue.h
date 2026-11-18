#pragma once

#include <concepts>
#include <cstdint>
#include <limits>

namespace scoof {
    using FixedValue = std::uint64_t;
    using SignedFixedValue = std::int64_t;
    using FixedPrecision = std::uint8_t;

    // The bound of a precision: every precision is below it, and a value of none is asked for
    // at it, so that a function given it, or a product of precisions that reaches it, gives
    // nothing.
    inline constexpr FixedPrecision PRECISION_LIMIT = std::numeric_limits<FixedPrecision>::max();

    // The raw values a Fixed can hold: unsigned for amounts that cannot go below zero, signed
    // for those that can.
    template<typename Raw>
    concept FixedRep = std::same_as<Raw, FixedValue> || std::same_as<Raw, SignedFixedValue>;
}
