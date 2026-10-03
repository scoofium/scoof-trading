#pragma once

#include <cassert>
#include <compare>
#include <concepts>
#include <cstdint>
#include <limits>
#include <optional>
#include <string_view>

#include "decimal/Fixed.h"

namespace scoof {
    // The raw value of a Price or a Money, in units of 10^-precision.
    using SignedValue = std::int64_t;

    namespace details {
        // The precision of a SignedDecimal: a constant for a static one, so that it takes no
        // space, and a byte for a dynamic one, as in Fixed.
        template<std::uint8_t P>
        class PrecisionOf {
        public:
            constexpr explicit PrecisionOf(FixedPrecision) noexcept {}

            [[nodiscard]]
            static constexpr FixedPrecision precision() noexcept {
                return P;
            }
        };

        template<>
        class PrecisionOf<DYNAMIC_PRECISION> {
        public:
            constexpr explicit PrecisionOf(const FixedPrecision precision) noexcept:
                _precision(precision) {}

            [[nodiscard]]
            constexpr FixedPrecision precision() const noexcept {
                return _precision;
            }

        private:
            FixedPrecision _precision;
        };

        [[nodiscard]]
        constexpr std::uint64_t magnitude(const SignedValue value) noexcept {
            return value < 0 ? 0 - static_cast<std::uint64_t>(value) : static_cast<std::uint64_t>(value);
        }

        // `magnitude` with the given sign, or nothing beyond std::int64_t's maximum. The range
        // is kept symmetric, so that negating a parsed or converted value cannot overflow.
        [[nodiscard]]
        constexpr std::optional<SignedValue> with_sign(const std::uint64_t magnitude, const bool negative) noexcept {
            if (magnitude > static_cast<std::uint64_t>(std::numeric_limits<SignedValue>::max())) {
                return std::nullopt;
            }
            const auto value = static_cast<SignedValue>(magnitude);
            return negative ? -value : value;
        }

        // Two's complement arithmetic, wrapping like the unsigned operators do. The operators
        // compute with these and assert the checked_ versions separately: computing through
        // checked_add() would leave a select on its overflow flag in release builds, which
        // stops the compiler from vectorizing loops over values.
        [[nodiscard]]
        constexpr SignedValue wrapping_add(const SignedValue a, const SignedValue b) noexcept {
            return static_cast<SignedValue>(static_cast<std::uint64_t>(a) + static_cast<std::uint64_t>(b));
        }

        [[nodiscard]]
        constexpr SignedValue wrapping_sub(const SignedValue a, const SignedValue b) noexcept {
            return static_cast<SignedValue>(static_cast<std::uint64_t>(a) - static_cast<std::uint64_t>(b));
        }

        [[nodiscard]]
        constexpr SignedValue wrapping_mul(const SignedValue a, const SignedValue b) noexcept {
            return static_cast<SignedValue>(static_cast<std::uint64_t>(a) * static_cast<std::uint64_t>(b));
        }

        // Whether an operation stays in range, for asserts.
        [[nodiscard]]
        constexpr bool add_fits(const SignedValue a, const SignedValue b) noexcept {
            SignedValue ignored = 0;
            return detail::checked_add(a, b, ignored);
        }

        [[nodiscard]]
        constexpr bool sub_fits(const SignedValue a, const SignedValue b) noexcept {
            SignedValue ignored = 0;
            return detail::checked_sub(a, b, ignored);
        }

        [[nodiscard]]
        constexpr bool mul_fits(const SignedValue a, const SignedValue b) noexcept {
            SignedValue ignored = 0;
            return detail::checked_mul(a, b, ignored);
        }

        // `value` rescaled from precision `from` to `to`, as Fixed's rescale does for its
        // magnitude: exact when finer, rounded half away from zero when coarser.
        [[nodiscard]]
        constexpr std::optional<SignedValue> rescale_signed(const SignedValue value, const FixedPrecision from, const FixedPrecision to) noexcept {
            FixedValue raw = magnitude(value);
            if (!rescale_raw(raw, from, to)) {
                return std::nullopt;
            }
            return with_sign(raw, value < 0);
        }
    }

    // A signed decimal: a raw std::int64_t in units of 10^-precision, with the precision fixed
    // at compile time (P) or carried at run time (DYNAMIC_PRECISION), as in Fixed.
    //
    // It is the representation of Price and Money, told apart by `Tag`, so that the two never
    // mix: values of one kind add, subtract, compare, scale and divide by counts, and the only
    // way between kinds is Price * Quantity = Money. The rules otherwise follow Fixed's: equal
    // precisions for anything but ==, unchecked operators that assert in debug builds, and
    // checked_ functions that report overflow instead. Rounding is half away from zero, which
    // is from()'s half up for positive values, mirrored for negative ones.
    template<typename Tag, std::uint8_t P>
    class SignedDecimal final: private details::PrecisionOf<P> {
    public:
        constexpr explicit SignedDecimal(const SignedValue raw, const FixedPrecision precision) noexcept:
            details::PrecisionOf<P>(precision),
            _raw(raw) {}

        using details::PrecisionOf<P>::precision;

        [[nodiscard]]
        constexpr SignedValue raw() const noexcept {
            return _raw;
        }

        // Nearest value to `value`, rounding half away from zero; nothing for NaN, infinities
        // and anything whose raw value does not fit.
        template<std::floating_point F>
        [[nodiscard]]
        static constexpr std::optional<SignedDecimal> from(const F value) noexcept requires (P != DYNAMIC_PRECISION) {
            // NaN is not below zero, and Fixed::from rejects it.
            const bool negative = value < 0;
            const auto magnitude = Fixed<P>::from(negative ? -value : value);
            if (!magnitude) {
                return std::nullopt;
            }
            const auto raw = details::with_sign(magnitude->raw(), negative);
            if (!raw) {
                return std::nullopt;
            }
            return SignedDecimal(*raw, P);
        }

        // Parses Fixed's format with an optional leading '-', e.g. "-0.25" at precision 4.
        [[nodiscard]]
        static constexpr std::optional<SignedDecimal> from(std::string_view text, const FixedPrecision precision) noexcept requires (P == DYNAMIC_PRECISION) {
            const bool negative = text.starts_with('-');
            if (negative) {
                text.remove_prefix(1);
            }
            const auto magnitude = Fixed<>::from(text, precision);
            if (!magnitude) {
                return std::nullopt;
            }
            const auto raw = details::with_sign(magnitude->raw(), negative);
            if (!raw) {
                return std::nullopt;
            }
            return SignedDecimal(*raw, precision);
        }

    private:
        SignedValue _raw;
    };

    // Equal when both the raw value and the precision are, as for Fixed; never asserts.
    template<typename Tag, std::uint8_t P>
    [[nodiscard]]
    constexpr bool operator==(const SignedDecimal<Tag, P> a, const SignedDecimal<Tag, P> b) noexcept {
        return a.raw() == b.raw() && a.precision() == b.precision();
    }

    template<typename Tag, std::uint8_t P>
    [[nodiscard]]
    constexpr std::strong_ordering operator<=>(const SignedDecimal<Tag, P> a, const SignedDecimal<Tag, P> b) noexcept {
        assert(a.precision() == b.precision() && "ordering values of different precisions");
        return a.raw() <=> b.raw();
    }

    template<typename Tag, std::uint8_t P>
    [[nodiscard]]
    constexpr SignedDecimal<Tag, P> operator+(const SignedDecimal<Tag, P> a, const SignedDecimal<Tag, P> b) noexcept {
        assert(a.precision() == b.precision() && "adding values of different precisions");
        assert(details::add_fits(a.raw(), b.raw()) && "addition overflowed");
        return SignedDecimal<Tag, P>(details::wrapping_add(a.raw(), b.raw()), a.precision());
    }

    template<typename Tag, std::uint8_t P>
    [[nodiscard]]
    constexpr SignedDecimal<Tag, P> operator-(const SignedDecimal<Tag, P> a, const SignedDecimal<Tag, P> b) noexcept {
        assert(a.precision() == b.precision() && "subtracting values of different precisions");
        assert(details::sub_fits(a.raw(), b.raw()) && "subtraction overflowed");
        return SignedDecimal<Tag, P>(details::wrapping_sub(a.raw(), b.raw()), a.precision());
    }

    template<typename Tag, std::uint8_t P>
    [[nodiscard]]
    constexpr SignedDecimal<Tag, P> operator-(const SignedDecimal<Tag, P> a) noexcept {
        assert(a.raw() != std::numeric_limits<SignedValue>::min() && "negation overflowed");
        return SignedDecimal<Tag, P>(-a.raw(), a.precision());
    }

    template<typename Tag, std::uint8_t P>
    constexpr SignedDecimal<Tag, P>& operator+=(SignedDecimal<Tag, P>& a, const SignedDecimal<Tag, P> b) noexcept {
        return a = a + b;
    }

    template<typename Tag, std::uint8_t P>
    constexpr SignedDecimal<Tag, P>& operator-=(SignedDecimal<Tag, P>& a, const SignedDecimal<Tag, P> b) noexcept {
        return a = a - b;
    }

    // Scales by a count, e.g. a tick size by a number of ticks; the precision stays.
    template<typename Tag, std::uint8_t P>
    [[nodiscard]]
    constexpr SignedDecimal<Tag, P> operator*(const SignedDecimal<Tag, P> a, const std::int64_t count) noexcept {
        assert(details::mul_fits(a.raw(), count) && "multiplication overflowed");
        return SignedDecimal<Tag, P>(details::wrapping_mul(a.raw(), count), a.precision());
    }

    template<typename Tag, std::uint8_t P>
    [[nodiscard]]
    constexpr SignedDecimal<Tag, P> operator*(const std::int64_t count, const SignedDecimal<Tag, P> a) noexcept {
        return a * count;
    }

    // Divides by a count at the same precision, rounding half away from zero: the mid of
    // 1.00 and 1.03 is 1.02, and of -1.00 and -1.03 is -1.02. `divisor` must not be zero.
    template<typename Tag, std::uint8_t P>
    [[nodiscard]]
    constexpr SignedDecimal<Tag, P> operator/(const SignedDecimal<Tag, P> a, const std::int64_t divisor) noexcept {
        assert(divisor != 0 && "division by zero");
        const std::uint64_t quotient = detail::divide_half_up(details::magnitude(a.raw()), details::magnitude(divisor));
        const bool negative = (a.raw() < 0) != (divisor < 0);
        // Out of range only for the minimum divided by -1 or 1.
        assert(details::with_sign(quotient, negative).has_value() && "division overflowed");
        const auto raw = static_cast<SignedValue>(quotient);
        return SignedDecimal<Tag, P>(negative ? details::wrapping_sub(0, raw) : raw, a.precision());
    }

    template<typename Tag, std::uint8_t P>
    [[nodiscard]]
    constexpr std::optional<SignedDecimal<Tag, P>> checked_add(const SignedDecimal<Tag, P> a, const SignedDecimal<Tag, P> b) noexcept {
        SignedValue raw = 0;
        if (a.precision() != b.precision() || !detail::checked_add(a.raw(), b.raw(), raw)) {
            return std::nullopt;
        }
        return SignedDecimal<Tag, P>(raw, a.precision());
    }

    template<typename Tag, std::uint8_t P>
    [[nodiscard]]
    constexpr std::optional<SignedDecimal<Tag, P>> checked_sub(const SignedDecimal<Tag, P> a, const SignedDecimal<Tag, P> b) noexcept {
        SignedValue raw = 0;
        if (a.precision() != b.precision() || !detail::checked_sub(a.raw(), b.raw(), raw)) {
            return std::nullopt;
        }
        return SignedDecimal<Tag, P>(raw, a.precision());
    }

    template<typename Tag, std::uint8_t P>
    [[nodiscard]]
    constexpr std::optional<SignedDecimal<Tag, P>> checked_mul(const SignedDecimal<Tag, P> a, const std::int64_t count) noexcept {
        SignedValue raw = 0;
        if (!detail::checked_mul(a.raw(), count, raw)) {
            return std::nullopt;
        }
        return SignedDecimal<Tag, P>(raw, a.precision());
    }

    // The same value at precision R: exact when R is finer, rounded half away from zero when
    // coarser. Nothing when the finer value does not fit.
    template<std::uint8_t R, typename Tag, std::uint8_t P> requires (P != DYNAMIC_PRECISION && R != DYNAMIC_PRECISION)
    [[nodiscard]]
    constexpr std::optional<SignedDecimal<Tag, R>> rescale(const SignedDecimal<Tag, P> value) noexcept {
        const auto raw = details::rescale_signed(value.raw(), P, R);
        if (!raw) {
            return std::nullopt;
        }
        return SignedDecimal<Tag, R>(*raw, R);
    }

    // The same value at `precision`, as above; nothing for the DYNAMIC_PRECISION sentinel.
    template<typename Tag>
    [[nodiscard]]
    constexpr std::optional<SignedDecimal<Tag, DYNAMIC_PRECISION>> rescale(const SignedDecimal<Tag, DYNAMIC_PRECISION> value, const FixedPrecision precision) noexcept {
        if (precision == DYNAMIC_PRECISION) {
            return std::nullopt;
        }
        const auto raw = details::rescale_signed(value.raw(), value.precision(), precision);
        if (!raw) {
            return std::nullopt;
        }
        return SignedDecimal<Tag, DYNAMIC_PRECISION>(*raw, precision);
    }
}
