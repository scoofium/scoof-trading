#pragma once

#include <cstddef>
#include <cstdint>
#include <iterator>
#include <limits>

namespace scoof::detail {
    [[nodiscard]]
    constexpr double pow10(std::uint8_t exp) noexcept {
        double scale = 1.0;
        for (std::uint8_t i = 0; i < exp; ++i) {
            scale *= 10.0;
        }

        return scale;
    }

    // Powers of ten that still fit in the raw value; the largest index is digits10.
    inline constexpr std::uint64_t POW10_U64[] = {
        1ull,
        10ull,
        100ull,
        1000ull,
        10000ull,
        100000ull,
        1000000ull,
        10000000ull,
        100000000ull,
        1000000000ull,
        10000000000ull,
        100000000000ull,
        1000000000000ull,
        10000000000000ull,
        100000000000000ull,
        1000000000000000ull,
        10000000000000000ull,
        100000000000000000ull,
        1000000000000000000ull,
        10000000000000000000ull,
    };

    // A decimal with this many digits always fits, so a parse that stays within the
    // budget needs no overflow check at all.
    inline constexpr std::size_t SAFE_DIGITS = std::numeric_limits<std::uint64_t>::digits10;

    // Shifts `value` one decimal digit left and appends `digit`, reporting overflow
    // instead of wrapping. `value` is left untouched when the operation would overflow.
    [[nodiscard]]
    constexpr bool shift_digit(std::uint64_t& value, std::uint64_t digit) noexcept {
        constexpr std::uint64_t max_raw = std::numeric_limits<std::uint64_t>::max();
        if (value > max_raw / 10) {
            return false;
        }

        const std::uint64_t shifted = value * 10;
        if (shifted > max_raw - digit) {
            return false;
        }

        value = shifted + digit;
        return true;
    }

    // One unsigned compare: anything below '0' wraps past nine.
    [[nodiscard]]
    static constexpr bool is_digit(char c) noexcept {
        return static_cast<unsigned>(static_cast<unsigned char>(c) - '0') < 10u;
    }

    [[nodiscard]]
    static constexpr std::uint64_t digit_of(char c) noexcept {
        return static_cast<std::uint64_t>(static_cast<unsigned char>(c) - '0');
    }

    template<bool Checked>
    static constexpr bool fold_digits(std::uint64_t& raw, const char*& cursor, const char* limit) noexcept {
        for (; cursor != limit && is_digit(*cursor); ++cursor) {
            if constexpr (Checked) {
                if (!detail::shift_digit(raw, digit_of(*cursor))) {
                    return false;
                }
            } else {
                raw = raw * 10 + digit_of(*cursor);
            }
        }

        return true;
    }

    template<bool Checked>
    static constexpr bool scale_by_pow10(std::uint64_t& raw, std::size_t exp) noexcept {
        if constexpr (Checked) {
            // Zero stays zero at any scale, however absurd the requested precision.
            if (raw == 0) {
                return true;
            }

            if (exp >= std::size(detail::POW10_U64)) {
                return false;
            }

            const std::uint64_t factor = detail::POW10_U64[exp];
            if (raw > std::numeric_limits<std::uint64_t>::max() / factor) {
                return false;
            }

            raw *= factor;
        } else {
            raw *= detail::POW10_U64[exp];
        }

        return true;
    }

    // Overflow-checked unsigned arithmetic: stores the result and returns true, or leaves `out`
    // untouched and returns false. The builtins compile to the operation plus a flag test.
    [[nodiscard]]
    constexpr bool checked_add(const std::uint64_t a, const std::uint64_t b, std::uint64_t& out) noexcept {
#if defined(__GNUC__) || defined(__clang__)
        std::uint64_t result;
        if (__builtin_add_overflow(a, b, &result)) {
            return false;
        }
        out = result;
#else
        if (a > std::numeric_limits<std::uint64_t>::max() - b) {
            return false;
        }
        out = a + b;
#endif
        return true;
    }

    [[nodiscard]]
    constexpr bool checked_sub(const std::uint64_t a, const std::uint64_t b, std::uint64_t& out) noexcept {
        if (a < b) {
            return false;
        }
        out = a - b;
        return true;
    }

    [[nodiscard]]
    constexpr bool checked_mul(const std::uint64_t a, const std::uint64_t b, std::uint64_t& out) noexcept {
#if defined(__GNUC__) || defined(__clang__)
        std::uint64_t result;
        if (__builtin_mul_overflow(a, b, &result)) {
            return false;
        }
        out = result;
#else
        if (b != 0 && a > std::numeric_limits<std::uint64_t>::max() / b) {
            return false;
        }
        out = a * b;
#endif
        return true;
    }

    // The same for signed values: overflow is leaving the range of std::int64_t.
    [[nodiscard]]
    constexpr bool checked_add(const std::int64_t a, const std::int64_t b, std::int64_t& out) noexcept {
#if defined(__GNUC__) || defined(__clang__)
        std::int64_t result;
        if (__builtin_add_overflow(a, b, &result)) {
            return false;
        }
        out = result;
#else
        constexpr std::int64_t max = std::numeric_limits<std::int64_t>::max();
        constexpr std::int64_t min = std::numeric_limits<std::int64_t>::min();
        if ((b > 0 && a > max - b) || (b < 0 && a < min - b)) {
            return false;
        }
        out = a + b;
#endif
        return true;
    }

    [[nodiscard]]
    constexpr bool checked_sub(const std::int64_t a, const std::int64_t b, std::int64_t& out) noexcept {
#if defined(__GNUC__) || defined(__clang__)
        std::int64_t result;
        if (__builtin_sub_overflow(a, b, &result)) {
            return false;
        }
        out = result;
#else
        constexpr std::int64_t max = std::numeric_limits<std::int64_t>::max();
        constexpr std::int64_t min = std::numeric_limits<std::int64_t>::min();
        if ((b < 0 && a > max + b) || (b > 0 && a < min + b)) {
            return false;
        }
        out = a - b;
#endif
        return true;
    }

    [[nodiscard]]
    constexpr bool checked_mul(const std::int64_t a, const std::int64_t b, std::int64_t& out) noexcept {
#if defined(__GNUC__) || defined(__clang__)
        std::int64_t result;
        if (__builtin_mul_overflow(a, b, &result)) {
            return false;
        }
        out = result;
#else
        // Multiplies the magnitudes, then checks the signed range, which reaches one further below zero.
        const auto magnitude = [](const std::int64_t v) { return v < 0 ? 0 - static_cast<std::uint64_t>(v) : static_cast<std::uint64_t>(v); };
        std::uint64_t product = 0;
        if (!checked_mul(magnitude(a), magnitude(b), product)) {
            return false;
        }
        const bool negative = (a < 0) != (b < 0);
        const auto limit = static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max()) + (negative ? 1 : 0);
        if (product > limit) {
            return false;
        }
        out = negative ? static_cast<std::int64_t>(0 - product) : static_cast<std::int64_t>(product);
#endif
        return true;
    }

    // `value / divisor`, rounded half up. `divisor` must not be zero. Never overflows: the
    // quotient is at most max / 2 whenever there is a remainder to round.
    [[nodiscard]]
    constexpr std::uint64_t divide_half_up(const std::uint64_t value, const std::uint64_t divisor) noexcept {
        const std::uint64_t quotient = value / divisor;
        const std::uint64_t remainder = value % divisor;
        // remainder >= divisor / 2, written so that it cannot overflow.
        return quotient + (remainder >= divisor - remainder ? 1 : 0);
    }

    // Drops `exp` decimal digits from `value`, rounding half up.
    [[nodiscard]]
    constexpr std::uint64_t drop_digits_half_up(const std::uint64_t value, const std::size_t exp) noexcept {
        if (exp >= std::size(POW10_U64)) {
            return 0; // even the raw maximum is below half of 10^20
        }
        return divide_half_up(value, POW10_U64[exp]);
    }
}