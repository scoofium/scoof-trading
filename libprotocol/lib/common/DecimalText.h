#pragma once

#include <cstddef>
#include <optional>
#include <string_view>

#include "decimal/DynamicPrecision.h"
#include "decimal/Fixed.h"
#include "decimal/FixedValue.h"

namespace scoof::protocol {
    // A decimal as an exchange sends it, exact, at the precision it was written with.
    using Decimal = SignedFixed<>;

    // Parses "123.45" at precision 2, "-0.5" at 1 and "42" at 0: the precision is the number of
    // digits after the point, so that nothing is rounded. Nothing for anything else, including
    // an empty string, an exponent, or more digits than a Decimal holds.
    [[nodiscard]]
    constexpr std::optional<Decimal> parse_decimal(const std::string_view text) noexcept {
        const std::size_t point = text.find('.');
        const std::size_t precision = point == std::string_view::npos ? 0 : text.size() - point - 1;
        if (precision >= DYNAMIC_PRECISION) {
            return std::nullopt;
        }
        return Decimal::from(text, static_cast<FixedPrecision>(precision));
    }
}
