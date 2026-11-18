#pragma once

#include <array>
#include <bit>
#include <compare>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <limits>
#include <optional>

#include "tools/decimal/FixedValue.h"
#include "tools/decimal/details/MathUtils.h"

namespace scoof::details {
    // An unsigned integer of 256 bits, four 64-bit limbs, the least significant first: wide
    // enough for the product of three raw values, and that scaled by a power of ten, which a
    // value worked out at a precision may come to on the way to its result (product_at(),
    // quotient_at()). Portable rather than fast, as MSVC has no __int128; a value, of any thread.
    class WideUnsigned final {
    public:
        static constexpr std::size_t LIMBS = 4;
        static constexpr std::size_t BITS = LIMBS * 64;

        constexpr WideUnsigned() noexcept = default;

        constexpr explicit WideUnsigned(const FixedValue value) noexcept:
            _limbs{value, 0, 0, 0} {}

        // Multiplies by `factor`; false, leaving the value as it was, when the product does not fit.
        [[nodiscard]]
        constexpr bool multiply(const FixedValue factor) noexcept {
            std::array<FixedValue, LIMBS> product{};
            FixedValue carry = 0;
            for (std::size_t i = 0; i < LIMBS; ++i) {
                const auto [hi, lo] = multiply_wide(_limbs[i], factor);
                product[i] = lo + carry;
                // hi is at most 2^64 - 2, so that the carry into it cannot overflow.
                carry = hi + (product[i] < carry ? 1 : 0);
            }
            if (carry != 0) {
                return false;
            }
            _limbs = product;
            return true;
        }

        // Multiplies by 10^exp; false, leaving the value as it was, when that does not fit. Zero
        // stays zero at any scale.
        [[nodiscard]]
        constexpr bool multiply_pow10(std::size_t exp) noexcept {
            if (is_zero()) {
                return true;
            }
            WideUnsigned scaled = *this;
            constexpr std::size_t STEP = std::size(POW10_U64) - 1;
            while (exp > 0) {
                const std::size_t step = exp < STEP ? exp : STEP;
                if (!scaled.multiply(POW10_U64[step])) {
                    return false;
                }
                exp -= step;
            }
            *this = scaled;
            return true;
        }

        [[nodiscard]]
        constexpr bool is_zero() const noexcept {
            return bit_width() == 0;
        }

        // The number of bits it takes, 0 for zero.
        [[nodiscard]]
        constexpr std::size_t bit_width() const noexcept {
            for (std::size_t i = LIMBS; i > 0; --i) {
                if (_limbs[i - 1] != 0) {
                    return (i - 1) * 64 + static_cast<std::size_t>(std::bit_width(_limbs[i - 1]));
                }
            }
            return 0;
        }

        // The value, when it fits a FixedValue.
        [[nodiscard]]
        constexpr std::optional<FixedValue> narrow() const noexcept {
            return bit_width() <= 64 ? std::optional(_limbs[0]) : std::nullopt;
        }

        [[nodiscard]]
        constexpr bool bit(const std::size_t index) const noexcept {
            return ((_limbs[index / 64] >> (index % 64)) & 1) != 0;
        }

        // Shifts left by one, `in` the new lowest bit, returning the bit shifted out of the top.
        constexpr bool shift_left(const bool in) noexcept {
            const bool out = (_limbs[LIMBS - 1] >> 63) != 0;
            for (std::size_t i = LIMBS - 1; i > 0; --i) {
                _limbs[i] = (_limbs[i] << 1) | (_limbs[i - 1] >> 63);
            }
            _limbs[0] = (_limbs[0] << 1) | (in ? 1 : 0);
            return out;
        }

        // Subtracts `other`, wrapping as unsigned arithmetic does.
        constexpr void subtract(const WideUnsigned& other) noexcept {
            FixedValue borrow = 0;
            for (std::size_t i = 0; i < LIMBS; ++i) {
                const FixedValue minuend = _limbs[i];
                const FixedValue difference = minuend - other._limbs[i] - borrow;
                borrow = (minuend < other._limbs[i] || (minuend == other._limbs[i] && borrow != 0)) ? 1 : 0;
                _limbs[i] = difference;
            }
        }

        friend constexpr bool operator==(const WideUnsigned&, const WideUnsigned&) noexcept = default;

        friend constexpr std::strong_ordering operator<=>(const WideUnsigned& a, const WideUnsigned& b) noexcept {
            for (std::size_t i = LIMBS; i > 0; --i) {
                if (a._limbs[i - 1] != b._limbs[i - 1]) {
                    return a._limbs[i - 1] <=> b._limbs[i - 1];
                }
            }
            return std::strong_ordering::equal;
        }

    private:
        std::array<FixedValue, LIMBS> _limbs{};
    };

    // `numerator / divisor` rounded half up, or nothing when that does not fit a FixedValue.
    // `divisor` must not be zero. Long division, one bit of the numerator at a time from its
    // highest; the remainder stays below `divisor`, so a shift overflows it by at most the bit
    // carried out, which the subtraction takes back.
    [[nodiscard]]
    constexpr std::optional<FixedValue> divide_half_up(const WideUnsigned& numerator, const WideUnsigned& divisor) noexcept {
        const std::size_t width = numerator.bit_width();
        // A numerator 65 bits or more wider than the divisor makes a quotient of 2^64 or more.
        if (width > divisor.bit_width() + 64) {
            return std::nullopt;
        }
        FixedValue quotient = 0;
        WideUnsigned remainder;
        for (std::size_t i = width; i > 0; --i) {
            const bool carry = remainder.shift_left(numerator.bit(i - 1));
            if (carry || remainder >= divisor) {
                remainder.subtract(divisor);
                if (i - 1 >= 64) {
                    return std::nullopt;
                }
                quotient |= FixedValue{1} << (i - 1);
            }
        }
        // remainder >= divisor / 2, written so that it cannot overflow.
        WideUnsigned rest = divisor;
        rest.subtract(remainder);
        if (remainder >= rest) {
            if (quotient == std::numeric_limits<FixedValue>::max()) {
                return std::nullopt;
            }
            ++quotient;
        }
        return quotient;
    }
}
