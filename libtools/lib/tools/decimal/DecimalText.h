#pragma once

#include <cstddef>
#include <optional>
#include <string_view>

#include "tools/decimal/DynamicPrecision.h"
#include "tools/decimal/Fixed.h"
#include "tools/decimal/FixedValue.h"

// Decimals read from their text, exactly: what reads the numbers people and exchanges write,
// sizes in a strategy file, deposits on a command line, prices in an exchange's messages.
namespace scoof {
    // Parses "123.45" at precision 2, "-0.5" at 1 and "42" at 0: the precision is the number of
    // digits after the point, so that nothing is rounded. Nothing for anything else, including
    // an empty string, an exponent, or more digits than a SignedFixed<> holds.
    [[nodiscard]]
    constexpr std::optional<SignedFixed<>> parse_decimal(const std::string_view text) noexcept {
        const std::size_t point = text.find('.');
        const std::size_t precision = point == std::string_view::npos ? 0 : text.size() - point - 1;
        if (precision >= DYNAMIC_PRECISION) {
            return std::nullopt;
        }
        return SignedFixed<>::from(text, static_cast<FixedPrecision>(precision));
    }

    // The digits a SignedFixed<> always holds, whatever they are: its raw value is a signed 64-bit integer.
    inline constexpr std::size_t DECIMAL_DIGITS = 18;

    // As parse_decimal(), but a value of more than DECIMAL_DIGITS significant digits, which
    // parse_decimal() rejects, is rounded half away from zero to as many decimals as fit:
    // "91884.8502560037982063" is 91884.8502560037982. Leading zeros do not count, so small
    // values keep their precision. For valuations, such as an account's equity, that exchanges
    // compute to more digits than they mean; never for prices or sizes, which must be exact.
    // Nothing when the integer part alone has more than DECIMAL_DIGITS.
    [[nodiscard]]
    constexpr std::optional<SignedFixed<>> parse_decimal_rounded(const std::string_view text) noexcept {
        if (const auto exact = parse_decimal(text)) {
            return exact;
        }
        const std::size_t point = text.find('.');
        if (point == std::string_view::npos) {
            return std::nullopt; // an integer that does not fit, or not a decimal
        }
        const std::size_t decimals = text.size() - point - 1;
        if (decimals >= DYNAMIC_PRECISION) {
            return std::nullopt;
        }
        // The digits from the first that is not zero, which is where the budget starts.
        std::size_t significant = 0;
        for (const char c: text) {
            if (c >= '1' && c <= '9') {
                significant += 1;
            } else if (c == '0' && significant != 0) {
                significant += 1;
            }
        }
        if (significant <= DECIMAL_DIGITS || significant - DECIMAL_DIGITS > decimals) {
            return std::nullopt; // fits, so rejected for another reason; or too large to round
        }
        return SignedFixed<>::from(text, static_cast<FixedPrecision>(decimals - (significant - DECIMAL_DIGITS)));
    }
}
