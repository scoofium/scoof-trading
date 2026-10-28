#pragma once

#include <algorithm>
#include <cstdint>
#include <optional>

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
    // |reference| * bps / 10000, exactly, at the finer of their precisions. False when that is
    // out of range.
    [[nodiscard]]
    constexpr bool within_bps(const Price<> price, const Price<> reference, const std::uint32_t bps) noexcept {
        const FixedPrecision precision = std::max(price.precision(), reference.precision());
        const auto at = rescale(price, precision);
        const auto from = rescale(reference, precision);
        const auto difference = at && from ? checked_sub(*at, *from) : std::nullopt;
        if (!difference) {
            return false;
        }
        
        const auto deviation = checked_mul(abs(*difference), 10'000);
        const auto allowed = checked_mul(abs(*from), bps);
        return deviation && allowed && *deviation <= *allowed;
    }
}
