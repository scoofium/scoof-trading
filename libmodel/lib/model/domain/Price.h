#pragma once

#include <cstdint>

#include "tools/decimal/DynamicPrecision.h"
#include "tools/decimal/Fixed.h"
#include "tools/decimal/FixedValue.h"

namespace scoof {
    struct PriceTag;

    // A price, signed: spreads, price changes and some instruments (calendar spreads, oil
    // futures in April 2020) go below zero. Prices add, subtract, compare, and scale and divide
    // by counts (a tick size times a number of ticks, a mid price); times a Quantity they make
    // Money. The rules are Fixed's.
    template<std::uint8_t P = DYNAMIC_PRECISION>
    using Price = Fixed<P, SignedFixedValue, PriceTag>;

    // Whether `price` is within `bps` basis points of `reference`: |price - reference| <=
    // |reference| * bps / 10000, exactly, whatever their precisions. False when that is out of
    // range.
    [[nodiscard]]
    constexpr bool within_bps(const Price<> price, const Price<> reference, const std::uint32_t bps) noexcept {
        const auto difference = checked_sub(price, reference);
        if (!difference) {
            return false;
        }

        const auto deviation = checked_mul(abs(*difference), 10'000);
        const auto allowed = checked_mul(abs(reference), bps);
        return deviation && allowed && *deviation <= *allowed;
    }
}
