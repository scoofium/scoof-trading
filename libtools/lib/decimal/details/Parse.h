#pragma once

#include <concepts>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <string_view>

#include "decimal/DynamicPrecision.h"
#include "decimal/FixedValue.h"
#include "MathUtils.h"

// Conversions into Fixed's raw units: parsing decimal strings and rounding floating point.
namespace scoof::details {
    // A decimal with this many digits always fits, so a parse that stays within the budget
    // needs no overflow check at all.
    inline constexpr std::size_t SAFE_DIGITS = std::numeric_limits<FixedValue>::digits10;

    // One unsigned compare: anything below '0' wraps past nine.
    [[nodiscard]]
    constexpr bool is_digit(const char c) noexcept {
        return static_cast<unsigned>(static_cast<unsigned char>(c) - '0') < 10u;
    }

    [[nodiscard]]
    constexpr FixedValue digit_of(const char c) noexcept {
        return static_cast<FixedValue>(static_cast<unsigned char>(c) - '0');
    }

    // Shifts `value` one decimal digit left and appends `digit`, or returns false, leaving it
    // untouched, when that would overflow.
    [[nodiscard]]
    constexpr bool shift_digit(FixedValue& value, const FixedValue digit) noexcept {
        FixedValue shifted = 0;
        if (!checked_mul<FixedValue>(value, 10, shifted) || !checked_add(shifted, digit, value)) {
            return false;
        }
        return true;
    }

    // Folds the digits from `cursor` up to `limit` into `raw` without overflow checks, stopping
    // at the first other character.
    //
    // One digit at a time: converting eight at once (SWAR) measured no faster on prices and
    // sizes as exchanges send them, whose runs of digits are short, and only won on numbers of
    // 18 digits and more.
    constexpr void fold_digits(FixedValue& raw, const char*& cursor, const char* const limit) noexcept {
        for (; cursor != limit && is_digit(*cursor); ++cursor) {
            raw = raw * 10 + digit_of(*cursor);
        }
    }

    // The same with overflow checks, for numbers too long to be sure they fit: returns false
    // on overflow. Rare enough to go one digit at a time.
    [[nodiscard]]
    constexpr bool fold_digits_checked(FixedValue& raw, const char*& cursor, const char* const limit) noexcept {
        for (; cursor != limit && is_digit(*cursor); ++cursor) {
            if (!shift_digit(raw, digit_of(*cursor))) {
                return false;
            }
        }
        return true;
    }

    // Parses an unsigned decimal, digits with an optional fraction ("123.45"), into units of
    // 10^-precision, rounding the digits beyond the precision half up. Nothing for anything
    // else, including signs, exponents and whitespace, or a value beyond FixedValue.
    [[nodiscard]]
    constexpr std::optional<FixedValue> parse_magnitude(const std::string_view text, const FixedPrecision precision) noexcept {
        if (precision == DYNAMIC_PRECISION) {
            return std::nullopt;
        }

        const char* const begin = text.data();
        const char* const end = begin + text.size();
        const char* cursor = begin;
        FixedValue raw = 0;

        // The first SAFE_DIGITS digits always fit; only longer integer parts need checks.
        fold_digits(raw, cursor, static_cast<std::size_t>(end - cursor) <= SAFE_DIGITS ? end : cursor + SAFE_DIGITS);
        if (!fold_digits_checked(raw, cursor, end)) {
            return std::nullopt;
        }

        const auto int_digits = static_cast<std::size_t>(cursor - begin);
        if (int_digits == 0) {
            return std::nullopt;
        }

        // Whether the integer and fraction digits, and the zeros padding the fraction to the
        // precision, fit without checks.
        const bool fits = int_digits + precision <= SAFE_DIGITS;

        bool round_up = false;
        std::size_t kept = 0;
        if (cursor != end) {
            if (*cursor != '.') {
                return std::nullopt;
            }

            ++cursor;
            if (cursor == end || !is_digit(*cursor)) {
                return std::nullopt;
            }

            // Stops at the precision rather than testing a counter on every digit.
            const char* const frac_begin = cursor;
            const char* const frac_limit = static_cast<std::size_t>(end - cursor) < precision ? end : cursor + precision;
            if (fits) {
                fold_digits(raw, cursor, frac_limit);
            } else if (!fold_digits_checked(raw, cursor, frac_limit)) {
                return std::nullopt;
            }

            if (cursor != frac_limit) {
                return std::nullopt; // a non-digit within the fraction
            }

            kept = static_cast<std::size_t>(cursor - frac_begin);
            if (cursor != end) {
                // Digits beyond the precision: the first decides the rounding, the rest must be digits.
                if (!is_digit(*cursor)) {
                    return std::nullopt;
                }
                round_up = digit_of(*cursor) >= 5;
                for (++cursor; cursor != end && is_digit(*cursor); ++cursor) {
                }
                if (cursor != end) {
                    return std::nullopt;
                }
            }
        }

        const std::size_t padding = precision - kept;
        if (fits) {
            raw *= POW10_U64[padding];
            return raw + (round_up ? 1 : 0);
        }

        if (!scale_by_pow10(raw, padding) || (round_up && raw == std::numeric_limits<FixedValue>::max())) {
            return std::nullopt;
        }
        return raw + (round_up ? 1 : 0);
    }

    // The magnitude of `value` in units of 10^-P, rounding half up; nothing for NaN, negative
    // values, infinity and anything beyond FixedValue.
    //
    // Rounds the scaled value by its fraction rather than by adding 0.5 and truncating, as
    // the addition rounds too: 0.49999999999999994 + 0.5 is exactly 1 in double, and so is the
    // sum for odd integers from 2^52 up, one too many.
    template<std::uint8_t P, std::floating_point F>
    [[nodiscard]]
    constexpr std::optional<FixedValue> scale_floating(const F value) noexcept {
        constexpr double scale = pow10(P);
        constexpr double integral_from = 0x1p52; // from here on every double is an integer
        constexpr double raw_limit = 0x1p64;

        const double scaled = static_cast<double>(value) * scale;
        // Comparisons against NaN are false, so NaN takes the same branch as a negative value.
        if (!(scaled >= 0.0)) {
            return std::nullopt;
        }
        if (scaled < integral_from) {
            // Below 2^52 the signed conversion is enough, and faster than the unsigned one.
            const auto whole = static_cast<std::int64_t>(scaled);
            const double fraction = scaled - static_cast<double>(whole); // exact
            return static_cast<FixedValue>(whole) + (fraction >= 0.5 ? 1 : 0);
        }
        if (!(scaled < raw_limit)) {
            return std::nullopt;
        }
        return static_cast<FixedValue>(scaled);
    }
}