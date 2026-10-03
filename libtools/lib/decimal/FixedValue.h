#pragma once

#include <concepts>
#include <cstdint>

namespace scoof {
    using FixedValue = std::uint64_t;
    using SignedFixedValue = std::int64_t;
    using FixedPrecision = std::uint8_t;

    // The raw values a Fixed can hold: unsigned for amounts that cannot go below zero, signed
    // for those that can.
    template<typename Raw>
    concept FixedRep = std::same_as<Raw, FixedValue> || std::same_as<Raw, SignedFixedValue>;
}