#pragma once

#include <compare>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <limits>
#include <optional>

#include "tools/decimal/FixedValue.h"

// Integer arithmetic for Fixed: overflow checks, wrapping, rounding division and moving values
// between precisions.
namespace scoof::details {
    // Powers of ten that fit in a FixedValue; the largest index is digits10.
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

    [[nodiscard]]
    constexpr double pow10(const std::uint8_t exp) noexcept {
        double scale = 1.0;
        for (std::uint8_t i = 0; i < exp; ++i) {
            scale *= 10.0;
        }
        return scale;
    }

    // Overflow-checked arithmetic: stores the result and returns true, or leaves `out`
    // untouched and returns false. The builtins compile to the operation plus a flag test.
    template<FixedRep Raw>
    [[nodiscard]]
    constexpr bool checked_add(const Raw a, const Raw b, Raw& out) noexcept {
#if defined(__GNUC__) || defined(__clang__)
        Raw result;
        if (__builtin_add_overflow(a, b, &result)) {
            return false;
        }
        out = result;
#else
        constexpr Raw max = std::numeric_limits<Raw>::max();
        constexpr Raw min = std::numeric_limits<Raw>::min();
        if ((b > 0 && a > max - b) || (b < 0 && a < min - b)) {
            return false;
        }
        out = a + b;
#endif
        return true;
    }

    template<FixedRep Raw>
    [[nodiscard]]
    constexpr bool checked_sub(const Raw a, const Raw b, Raw& out) noexcept {
#if defined(__GNUC__) || defined(__clang__)
        Raw result;
        if (__builtin_sub_overflow(a, b, &result)) {
            return false;
        }
        out = result;
#else
        constexpr Raw max = std::numeric_limits<Raw>::max();
        constexpr Raw min = std::numeric_limits<Raw>::min();
        if ((b < 0 && a > max + b) || (b > 0 && a < min + b)) {
            return false;
        }
        out = a - b;
#endif
        return true;
    }

    template<FixedRep Raw>
    [[nodiscard]]
    constexpr bool checked_mul(const Raw a, const Raw b, Raw& out) noexcept;

    // The magnitude of `value`, which for the signed minimum is one past the signed maximum.
    template<FixedRep Raw>
    [[nodiscard]]
    constexpr FixedValue magnitude(const Raw value) noexcept {
        if constexpr (std::signed_integral<Raw>) {
            return value < 0 ? 0 - static_cast<FixedValue>(value) : static_cast<FixedValue>(value);
        } else {
            return value;
        }
    }

    // `magnitude` with the given sign as a Raw, or nothing out of Raw's range, which for a
    // signed Raw reaches one further below zero than above.
    template<FixedRep Raw>
    [[nodiscard]]
    constexpr std::optional<Raw> with_sign(const FixedValue magnitude, const bool negative) noexcept {
        if constexpr (std::signed_integral<Raw>) {
            const FixedValue limit = static_cast<FixedValue>(std::numeric_limits<Raw>::max()) + (negative ? 1 : 0);
            if (magnitude > limit) {
                return std::nullopt;
            }
            return negative ? static_cast<Raw>(0 - magnitude) : static_cast<Raw>(magnitude);
        } else {
            if (negative && magnitude != 0) {
                return std::nullopt;
            }
            return magnitude;
        }
    }

    template<FixedRep Raw>
    constexpr bool checked_mul(const Raw a, const Raw b, Raw& out) noexcept {
#if defined(__GNUC__) || defined(__clang__)
        Raw result;
        if (__builtin_mul_overflow(a, b, &result)) {
            return false;
        }
        out = result;
        return true;
#else
        const FixedValue x = magnitude(a);
        const FixedValue y = magnitude(b);
        if (y != 0 && x > std::numeric_limits<FixedValue>::max() / y) {
            return false;
        }
        const auto result = with_sign<Raw>(x * y, (a < 0) != (b < 0));
        if (!result) {
            return false;
        }
        out = *result;
        return true;
#endif
    }

    // Two's complement arithmetic, which wraps for signed values as for unsigned ones. The
    // operators compute with these and assert the checked versions separately: computing
    // through checked_add() would leave a select on its overflow flag in release builds, which
    // stops the compiler from vectorizing loops over values.
    template<FixedRep Raw>
    [[nodiscard]]
    constexpr Raw wrapping_add(const Raw a, const Raw b) noexcept {
        return static_cast<Raw>(static_cast<FixedValue>(a) + static_cast<FixedValue>(b));
    }

    template<FixedRep Raw>
    [[nodiscard]]
    constexpr Raw wrapping_sub(const Raw a, const Raw b) noexcept {
        return static_cast<Raw>(static_cast<FixedValue>(a) - static_cast<FixedValue>(b));
    }

    template<FixedRep Raw>
    [[nodiscard]]
    constexpr Raw wrapping_mul(const Raw a, const Raw b) noexcept {
        return static_cast<Raw>(static_cast<FixedValue>(a) * static_cast<FixedValue>(b));
    }

    // Whether an operation stays in range, for asserts.
    template<FixedRep Raw>
    [[nodiscard]]
    constexpr bool add_fits(const Raw a, const Raw b) noexcept {
        Raw ignored = 0;
        return checked_add(a, b, ignored);
    }

    template<FixedRep Raw>
    [[nodiscard]]
    constexpr bool sub_fits(const Raw a, const Raw b) noexcept {
        Raw ignored = 0;
        return checked_sub(a, b, ignored);
    }

    template<FixedRep Raw>
    [[nodiscard]]
    constexpr bool mul_fits(const Raw a, const Raw b) noexcept {
        Raw ignored = 0;
        return checked_mul(a, b, ignored);
    }

    // `value / divisor`, rounded half up. `divisor` must not be zero. Never overflows: the
    // quotient is at most max / 2 whenever there is a remainder to round.
    [[nodiscard]]
    constexpr FixedValue divide_half_up(const FixedValue value, const FixedValue divisor) noexcept {
        const FixedValue quotient = value / divisor;
        const FixedValue remainder = value % divisor;
        // remainder >= divisor / 2, written so that it cannot overflow.
        return quotient + (remainder >= divisor - remainder ? 1 : 0);
    }

    // `value / divisor` rounded half away from zero, or nothing when it does not fit: only the
    // signed minimum divided by -1. `divisor` must not be zero.
    template<FixedRep Raw>
    [[nodiscard]]
    constexpr std::optional<Raw> divide_rounded(const Raw value, const Raw divisor) noexcept {
        if constexpr (std::signed_integral<Raw>) {
            return with_sign<Raw>(divide_half_up(magnitude(value), magnitude(divisor)), (value < 0) != (divisor < 0));
        } else {
            return divide_half_up(value, divisor);
        }
    }

    // The 128-bit product of `a` and `b`, as its high and low halves, from 32-bit halves:
    // portable rather than fast, as MSVC has no __int128.
    struct WideProduct {
        FixedValue hi;
        FixedValue lo;
    };

    [[nodiscard]]
    constexpr WideProduct multiply_wide(const FixedValue a, const FixedValue b) noexcept {
        constexpr FixedValue LOW = 0xFFFF'FFFF;
        const FixedValue a_lo = a & LOW;
        const FixedValue a_hi = a >> 32;
        const FixedValue b_lo = b & LOW;
        const FixedValue b_hi = b >> 32;
        const FixedValue p0 = a_lo * b_lo;
        const FixedValue p1 = a_lo * b_hi;
        const FixedValue p2 = a_hi * b_lo;
        const FixedValue p3 = a_hi * b_hi;
        const FixedValue mid = (p0 >> 32) + (p1 & LOW) + (p2 & LOW);
        return {.hi = p3 + (p1 >> 32) + (p2 >> 32) + (mid >> 32), .lo = (p0 & LOW) | (mid << 32)};
    }

    // `value * multiplier / divisor`, rounded half up, with the product kept in 128 bits so that
    // it cannot overflow: a share of an amount, such as the cost of part of a position. Returns
    // false when the quotient does not fit, leaving `out` untouched. `divisor` must not be zero.
    // Portable rather than fast: long division, as MSVC has no __int128.
    [[nodiscard]]
    constexpr bool mul_div_half_up(const FixedValue value, const FixedValue multiplier, const FixedValue divisor, FixedValue& out) noexcept {
        const auto [hi, lo] = multiply_wide(value, multiplier);
        if (hi >= divisor) {
            return false; // the quotient needs more than 64 bits
        }

        // Long division of hi:lo, one bit of lo at a time; the remainder stays below `divisor`,
        // so it overflows a shift by at most the bit carried out, which the subtraction takes.
        FixedValue quotient = 0;
        FixedValue remainder = hi;
        for (int bit = 63; bit >= 0; --bit) {
            const bool carry = (remainder >> 63) != 0;
            remainder = (remainder << 1) | ((lo >> bit) & 1);
            if (carry || remainder >= divisor) {
                remainder -= divisor;
                quotient |= FixedValue{1} << bit;
            }
        }
        // remainder >= divisor / 2, written so that it cannot overflow.
        if (remainder >= divisor - remainder) {
            if (quotient == std::numeric_limits<FixedValue>::max()) {
                return false;
            }
            ++quotient;
        }
        out = quotient;
        return true;
    }

    // `value * multiplier / divisor` rounded half away from zero, or nothing when it does not
    // fit Raw. `divisor` must not be zero.
    template<FixedRep Raw>
    [[nodiscard]]
    constexpr std::optional<Raw> mul_div_rounded(const Raw value, const FixedValue multiplier, const FixedValue divisor) noexcept {
        FixedValue quotient = 0;
        if (!mul_div_half_up(magnitude(value), multiplier, divisor, quotient)) {
            return std::nullopt;
        }
        return with_sign<Raw>(quotient, value < 0);
    }

    // Multiplies `raw` by 10^exp, or returns false when it does not fit. Zero fits at any scale,
    // however absurd the precision.
    [[nodiscard]]
    constexpr bool scale_by_pow10(FixedValue& raw, const std::size_t exp) noexcept {
        if (raw == 0) {
            return true;
        }
        if (exp >= std::size(POW10_U64)) {
            return false;
        }
        const FixedValue factor = POW10_U64[exp];
        if (raw > std::numeric_limits<FixedValue>::max() / factor) {
            return false;
        }
        raw *= factor;
        return true;
    }

    // Drops `exp` decimal digits from `value`, rounding half up.
    [[nodiscard]]
    constexpr FixedValue drop_digits_half_up(const FixedValue value, const std::size_t exp) noexcept {
        if (exp >= std::size(POW10_U64)) {
            return 0; // even the raw maximum is below half of 10^20
        }
        return divide_half_up(value, POW10_U64[exp]);
    }

    // Moves `value` from precision `from` to `to`: exact when adding digits, rounded half away
    // from zero when dropping them. Returns false when the value does not fit, leaving it as it
    // was. An out parameter rather than an optional: rescale() wrapping one optional in another
    // made a Fixed<> rescale 4x slower, as the copies stall store forwarding.
    template<FixedRep Raw>
    [[nodiscard]]
    constexpr bool rescale_value(Raw& value, const FixedPrecision from, const FixedPrecision to) noexcept {
        if (from == to) {
            return true;
        }
        FixedValue raw = magnitude(value);
        if (to >= from) {
            if (!scale_by_pow10(raw, to - from)) {
                return false;
            }
        } else {
            raw = drop_digits_half_up(raw, from - to);
        }
        const auto result = with_sign<Raw>(raw, value < 0);
        if (!result) {
            return false;
        }
        value = *result;
        return true;
    }

    // Whether `value` is below zero; never for an unsigned Raw, which a plain `value < 0` would
    // be warned of.
    template<FixedRep Raw>
    [[nodiscard]]
    constexpr bool is_negative(const Raw value) noexcept {
        if constexpr (std::signed_integral<Raw>) {
            return value < 0;
        } else {
            return false;
        }
    }

    // How `value * 10^exp` compares with `other`, exactly, whatever the exponent: the product
    // is kept in 128 bits, and from 10^20 on is beyond any FixedValue.
    [[nodiscard]]
    constexpr std::strong_ordering compare_scaled(const FixedValue value, const std::size_t exp, const FixedValue other) noexcept {
        if (value == 0) {
            return FixedValue{0} <=> other;
        }
        if (exp >= std::size(POW10_U64)) {
            return std::strong_ordering::greater;
        }
        const auto [hi, lo] = multiply_wide(value, POW10_U64[exp]);
        return hi != 0 ? std::strong_ordering::greater : lo <=> other;
    }

    // How `a` at precision `a_precision` compares in value with `b` at `b_precision`, exactly:
    // 1.5 at precision 1 is equal to 1.50 at precision 2. At one precision, the raw values do.
    template<FixedRep Raw>
    [[nodiscard]]
    constexpr std::strong_ordering compare_values(const Raw a, const FixedPrecision a_precision, const Raw b, const FixedPrecision b_precision) noexcept {
        if (a_precision == b_precision) {
            return a <=> b;
        }
        // Of different signs, the sign decides; of one, the magnitudes do, the other way round
        // below zero. The coarser one is scaled to the finer, which may take 128 bits.
        const bool negative = is_negative(a);
        if (negative != is_negative(b)) {
            return negative ? std::strong_ordering::less : std::strong_ordering::greater;
        }
        const std::strong_ordering magnitudes = a_precision < b_precision
            ? compare_scaled(magnitude(a), static_cast<std::size_t>(b_precision - a_precision), magnitude(b))
            : 0 <=> compare_scaled(magnitude(b), static_cast<std::size_t>(a_precision - b_precision), magnitude(a));
        return negative ? 0 <=> magnitudes : magnitudes;
    }
}
