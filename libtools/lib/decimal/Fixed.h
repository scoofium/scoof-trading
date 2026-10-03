#pragma once

#include <cassert>
#include <compare>
#include <concepts>
#include <cstdint>
#include <limits>
#include <optional>
#include <string_view>
#include <type_traits>

#include "details/FixedBase.h"
#include "details/MathUtils.h"
#include "FixedValue.h"
#include "decimal/DynamicPrecision.h"

namespace scoof {
    // The raw values a Fixed can hold: unsigned for amounts that cannot go below zero, signed
    // for those that can.
    template<typename Raw>
    concept FixedRep = std::same_as<Raw, FixedValue> || std::same_as<Raw, SignedFixedValue>;

    namespace details {
        // The magnitude of `price` in units of 10^-P, rounding half up; nothing for NaN,
        // negative values, infinity and anything beyond the unsigned raw range.
        template<std::uint8_t P, std::floating_point F>
        constexpr std::optional<FixedValue> scale_floating(const F price) noexcept {
            constexpr double scale = detail::pow10(P);
            constexpr double raw_limit = static_cast<double>(std::numeric_limits<std::uint64_t>::max());

            // Comparisons against NaN are always false, so NaN takes the same branch as a negative price.
            if (!(price >= 0.0)) {
                return std::nullopt;
            }

            const double ticks = price * scale + 0.5;
            if (!(ticks < raw_limit)) {
                return std::nullopt;
            }

            return static_cast<std::uint64_t>(ticks);
        }

        // Parses an unsigned decimal ("123.45") into units of 10^-precision, rounding half up.
        constexpr std::optional<FixedValue> parse_magnitude(const std::string_view price, const std::uint8_t precision) noexcept {
            if (precision == DYNAMIC_PRECISION) {
                return std::nullopt;
            }

            const char* const begin = price.data();
            const char* const end = begin + price.size();
            const char* cursor = begin;
            std::uint64_t raw = 0;

            const char* const unchecked_end = static_cast<std::size_t>(end - cursor) <= detail::SAFE_DIGITS
                ? end
                : cursor + detail::SAFE_DIGITS;

            detail::fold_digits<false>(raw, cursor, unchecked_end);
            if (!detail::fold_digits<true>(raw, cursor, end)) {
                return std::nullopt;
            }

            const std::size_t int_digits = static_cast<std::size_t>(cursor - begin);
            if (int_digits == 0) {
                return std::nullopt;
            }

            const bool fits = int_digits + precision <= detail::SAFE_DIGITS;

            bool round_up = false;
            std::size_t kept = 0;
            if (cursor != end) {
                if (*cursor != '.') {
                    return std::nullopt;
                }

                ++cursor;
                if (cursor == end || !detail::is_digit(*cursor)) {
                    return std::nullopt;
                }

                // Stop at the scale rather than testing a counter on every digit.
                const char* const frac_begin = cursor;
                const char* const frac_limit = static_cast<std::size_t>(end - cursor) < precision
                    ? end
                    : cursor + precision;

                if (fits) {
                    detail::fold_digits<false>(raw, cursor, frac_limit);
                } else if (!detail::fold_digits<true>(raw, cursor, frac_limit)) {
                    return std::nullopt;
                }

                if (cursor != frac_limit) {
                    return std::nullopt;
                }

                kept = static_cast<std::size_t>(cursor - frac_begin);
                if (cursor != end) {
                    if (!detail::is_digit(*cursor)) {
                        return std::nullopt;
                    }

                    round_up = detail::digit_of(*cursor) >= 5;
                    for (++cursor; cursor != end && detail::is_digit(*cursor); ++cursor) {
                    }

                    if (cursor != end) {
                        return std::nullopt;
                    }
                }
            }

            const std::size_t padding = precision - kept;
            if (fits) {
                detail::scale_by_pow10<false>(raw, padding);
                return raw + (round_up ? 1 : 0);
            }

            if (!detail::scale_by_pow10<true>(raw, padding)) {
                return std::nullopt;
            }

            if (round_up) {
                if (raw == std::numeric_limits<std::uint64_t>::max()) {
                    return std::nullopt;
                }

                ++raw;
            }

            return raw;
        }

        template<FixedRep Raw>
        [[nodiscard]]
        constexpr FixedValue magnitude(const Raw value) noexcept {
            if constexpr (std::signed_integral<Raw>) {
                return value < 0 ? 0 - static_cast<FixedValue>(value) : static_cast<FixedValue>(value);
            } else {
                return value;
            }
        }

        // `magnitude` with the given sign as a Raw, or nothing out of range. The signed range is
        // kept symmetric, so that negating a parsed, converted or rescaled value cannot overflow.
        template<FixedRep Raw>
        [[nodiscard]]
        constexpr std::optional<Raw> with_sign(const FixedValue magnitude, const bool negative) noexcept {
            if constexpr (std::signed_integral<Raw>) {
                if (magnitude > static_cast<FixedValue>(std::numeric_limits<Raw>::max())) {
                    return std::nullopt;
                }
                const auto value = static_cast<Raw>(magnitude);
                return negative ? -value : value;
            } else {
                if (negative && magnitude != 0) {
                    return std::nullopt;
                }
                return magnitude;
            }
        }

        // Two's complement arithmetic, which wraps for signed values as for unsigned ones. The
        // operators compute with these and assert the checked versions separately: computing
        // through detail::checked_add() would leave a select on its overflow flag in release
        // builds, which stops the compiler from vectorizing loops over values.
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
            return detail::checked_add(a, b, ignored);
        }

        template<FixedRep Raw>
        [[nodiscard]]
        constexpr bool sub_fits(const Raw a, const Raw b) noexcept {
            Raw ignored = 0;
            return detail::checked_sub(a, b, ignored);
        }

        template<FixedRep Raw>
        [[nodiscard]]
        constexpr bool mul_fits(const Raw a, const Raw b) noexcept {
            Raw ignored = 0;
            return detail::checked_mul(a, b, ignored);
        }

        // Moves the magnitude `raw` from precision `from` to `to`: exact when adding digits,
        // which can overflow and then returns false, and rounded half up when dropping them,
        // which cannot. An out parameter rather than an optional, so the callers build only one.
        constexpr bool rescale_raw(FixedValue& raw, const FixedPrecision from, const FixedPrecision to) noexcept {
            if (to >= from) {
                return detail::scale_by_pow10<true>(raw, to - from);
            }
            raw = detail::drop_digits_half_up(raw, from - to);
            return true;
        }
    }

    // A decimal number: a raw integer in units of 10^-precision, e.g. 123.45 is 12345 at
    // precision 2. The precision is fixed at compile time (P), or carried at run time with the
    // value (P = DYNAMIC_PRECISION, which makes a Fixed 16 bytes instead of 8).
    //
    // Raw is std::uint64_t for amounts that never go below zero, or std::int64_t for those
    // that do; see SignedFixed. Tag tells otherwise identical types apart, so that values of
    // different kinds cannot mix by accident, e.g. a Price and a Quantity: values of one type
    // add, subtract and compare, but tagged types only multiply where an operator* for them
    // says so.
    //
    // Rounding is half away from zero throughout: half up for positive values, mirrored for
    // negative ones.
    template<std::uint8_t P = DYNAMIC_PRECISION, FixedRep Raw = FixedValue, typename Tag = void>
    class Fixed final: public details::FixedBase<P, Raw> {
    public:
        using details::FixedBase<P, Raw>::FixedBase;

        // The nearest value to `price`, rounding half away from zero. Nothing for NaN,
        // infinities, values outside the raw range, and negative values when Raw is unsigned.
        template<std::floating_point F>
        [[nodiscard]]
        static constexpr std::optional<Fixed> from(const F price) noexcept requires (P != DYNAMIC_PRECISION) {
            // NaN is not below zero, and scale_floating rejects it.
            const bool negative = std::signed_integral<Raw> && price < 0;
            const auto magnitude = details::scale_floating<P>(negative ? -price : price);
            return make(magnitude, negative, P);
        }

        // Parses digits with an optional fraction, e.g. "123.45", rounding the digits beyond
        // `precision` half away from zero. A signed Fixed also takes a leading '-'.
        [[nodiscard]]
        static constexpr std::optional<Fixed> from(std::string_view price, const std::uint8_t precision) noexcept requires (P == DYNAMIC_PRECISION) {
            const bool negative = std::signed_integral<Raw> && price.starts_with('-');
            if (negative) {
                price.remove_prefix(1);
            }
            return make(details::parse_magnitude(price, precision), negative, precision);
        }

    private:
        static constexpr std::optional<Fixed> make(const std::optional<FixedValue> magnitude, const bool negative, const FixedPrecision precision) noexcept {
            if (!magnitude) {
                return std::nullopt;
            }
            const auto raw = details::with_sign<Raw>(*magnitude, negative);
            if (!raw) {
                return std::nullopt;
            }
            return Fixed(*raw, precision);
        }
    };

    template <std::uint8_t P = DYNAMIC_PRECISION>
    Fixed(FixedValue, FixedPrecision) -> Fixed<DYNAMIC_PRECISION>;

    // A Fixed that goes below zero.
    template<std::uint8_t P = DYNAMIC_PRECISION>
    using SignedFixed = Fixed<P, SignedFixedValue>;

    // Arithmetic
    //
    // Values of one type and precision add, subtract and compare; a Fixed<P> never mixes with
    // a Fixed<Q>, nor a signed one with an unsigned one: rescale() first. A Fixed<> carries its
    // precision at run time, so for it equal precisions are a precondition instead, checked by
    // assert. Multiplying two untagged values is exact and adds their precisions: price (2)
    // times quantity (8) is a notional at 10.
    //
    // The operators are unchecked, like the built-in ones: a result outside the raw range (for
    // an unsigned Fixed, below zero) is a precondition violation, caught by assert in debug
    // builds. The checked_ functions report it instead, as from() does, for values from outside.

    // The result of multiplying a Fixed<A> by a Fixed<B>.
    template<std::uint8_t A, std::uint8_t B, FixedRep Raw = FixedValue>
    using FixedProduct = Fixed<A == DYNAMIC_PRECISION ? DYNAMIC_PRECISION : static_cast<std::uint8_t>(A + B), Raw>;

    namespace details {
        // Static precisions multiply into one that is static too; dynamic ones only with each other.
        template<std::uint8_t A, std::uint8_t B>
        concept FixedMultipliable = (A == DYNAMIC_PRECISION && B == DYNAMIC_PRECISION)
            || (A != DYNAMIC_PRECISION && B != DYNAMIC_PRECISION && A + B < DYNAMIC_PRECISION);
    }

    // Equal when both the raw value and the precision are: 1.5 at precision 1 is not 1.50 at
    // precision 2. Unlike ordering, this never asserts, so mixed Fixed<> values can be searched.
    template<std::uint8_t P, FixedRep Raw, typename Tag>
    [[nodiscard]]
    constexpr bool operator==(const Fixed<P, Raw, Tag> a, const Fixed<P, Raw, Tag> b) noexcept {
        return a.raw() == b.raw() && a.precision() == b.precision();
    }

    template<std::uint8_t P, FixedRep Raw, typename Tag>
    [[nodiscard]]
    constexpr std::strong_ordering operator<=>(const Fixed<P, Raw, Tag> a, const Fixed<P, Raw, Tag> b) noexcept {
        assert(a.precision() == b.precision() && "ordering Fixed values of different precisions");
        return a.raw() <=> b.raw();
    }

    template<std::uint8_t P, FixedRep Raw, typename Tag>
    [[nodiscard]]
    constexpr Fixed<P, Raw, Tag> operator+(const Fixed<P, Raw, Tag> a, const Fixed<P, Raw, Tag> b) noexcept {
        assert(a.precision() == b.precision() && "adding Fixed values of different precisions");
        assert(details::add_fits(a.raw(), b.raw()) && "Fixed addition overflowed");
        return Fixed<P, Raw, Tag>(details::wrapping_add(a.raw(), b.raw()), a.precision());
    }

    template<std::uint8_t P, FixedRep Raw, typename Tag>
    [[nodiscard]]
    constexpr Fixed<P, Raw, Tag> operator-(const Fixed<P, Raw, Tag> a, const Fixed<P, Raw, Tag> b) noexcept {
        assert(a.precision() == b.precision() && "subtracting Fixed values of different precisions");
        if constexpr (std::signed_integral<Raw>) {
            assert(details::sub_fits(a.raw(), b.raw()) && "Fixed subtraction overflowed");
        } else {
            assert(a.raw() >= b.raw() && "Fixed subtraction went below zero");
        }
        return Fixed<P, Raw, Tag>(details::wrapping_sub(a.raw(), b.raw()), a.precision());
    }

    template<std::uint8_t P, FixedRep Raw, typename Tag> requires std::signed_integral<Raw>
    [[nodiscard]]
    constexpr Fixed<P, Raw, Tag> operator-(const Fixed<P, Raw, Tag> a) noexcept {
        assert(a.raw() != std::numeric_limits<Raw>::min() && "Fixed negation overflowed");
        return Fixed<P, Raw, Tag>(-a.raw(), a.precision());
    }

    template<std::uint8_t P, FixedRep Raw, typename Tag>
    constexpr Fixed<P, Raw, Tag>& operator+=(Fixed<P, Raw, Tag>& a, const Fixed<P, Raw, Tag> b) noexcept {
        return a = a + b;
    }

    template<std::uint8_t P, FixedRep Raw, typename Tag>
    constexpr Fixed<P, Raw, Tag>& operator-=(Fixed<P, Raw, Tag>& a, const Fixed<P, Raw, Tag> b) noexcept {
        return a = a - b;
    }

    // Exact: the precision of the product is the sum of the two. Untagged values only; a
    // tagged type defines which products make sense for it.
    template<std::uint8_t A, std::uint8_t B, FixedRep Raw> requires details::FixedMultipliable<A, B>
    [[nodiscard]]
    constexpr FixedProduct<A, B, Raw> operator*(const Fixed<A, Raw> a, const Fixed<B, Raw> b) noexcept {
        const unsigned precision = a.precision() + b.precision();
        assert(precision < DYNAMIC_PRECISION && "the product's precision is out of range");
        assert(details::mul_fits(a.raw(), b.raw()) && "Fixed multiplication overflowed");
        return FixedProduct<A, B, Raw>(details::wrapping_mul(a.raw(), b.raw()), static_cast<FixedPrecision>(precision));
    }

    // Scales by a count, e.g. a lot size by a number of lots; the precision stays.
    template<std::uint8_t P, FixedRep Raw, typename Tag>
    [[nodiscard]]
    constexpr Fixed<P, Raw, Tag> operator*(const Fixed<P, Raw, Tag> a, const std::type_identity_t<Raw> count) noexcept {
        assert(details::mul_fits(a.raw(), count) && "Fixed multiplication overflowed");
        return Fixed<P, Raw, Tag>(details::wrapping_mul(a.raw(), count), a.precision());
    }

    template<std::uint8_t P, FixedRep Raw, typename Tag>
    [[nodiscard]]
    constexpr Fixed<P, Raw, Tag> operator*(const std::type_identity_t<Raw> count, const Fixed<P, Raw, Tag> a) noexcept {
        return a * count;
    }

    // Divides by a count at the same precision, rounding half away from zero as from() does:
    // the mid of 1.00 and 1.03 is 1.02, and of -1.00 and -1.03 is -1.02. `divisor` must not be zero.
    template<std::uint8_t P, FixedRep Raw, typename Tag>
    [[nodiscard]]
    constexpr Fixed<P, Raw, Tag> operator/(const Fixed<P, Raw, Tag> a, const std::type_identity_t<Raw> divisor) noexcept {
        assert(divisor != 0 && "Fixed division by zero");
        if constexpr (std::signed_integral<Raw>) {
            const FixedValue quotient = detail::divide_half_up(details::magnitude(a.raw()), details::magnitude(divisor));
            const bool negative = (a.raw() < 0) != (divisor < 0);
            // Out of range only for the minimum divided by -1 or 1.
            assert(details::with_sign<Raw>(quotient, negative).has_value() && "Fixed division overflowed");
            const auto raw = static_cast<Raw>(quotient);
            return Fixed<P, Raw, Tag>(negative ? details::wrapping_sub<Raw>(0, raw) : raw, a.precision());
        } else {
            return Fixed<P, Raw, Tag>(detail::divide_half_up(a.raw(), divisor), a.precision());
        }
    }

    template<std::uint8_t P, FixedRep Raw, typename Tag>
    [[nodiscard]]
    constexpr std::optional<Fixed<P, Raw, Tag>> checked_add(const Fixed<P, Raw, Tag> a, const Fixed<P, Raw, Tag> b) noexcept {
        Raw raw = 0;
        if (a.precision() != b.precision() || !detail::checked_add(a.raw(), b.raw(), raw)) {
            return std::nullopt;
        }
        return Fixed<P, Raw, Tag>(raw, a.precision());
    }

    // Nothing when the result is out of range; for an unsigned Fixed, when `b` is greater than `a`.
    template<std::uint8_t P, FixedRep Raw, typename Tag>
    [[nodiscard]]
    constexpr std::optional<Fixed<P, Raw, Tag>> checked_sub(const Fixed<P, Raw, Tag> a, const Fixed<P, Raw, Tag> b) noexcept {
        Raw raw = 0;
        if (a.precision() != b.precision() || !detail::checked_sub(a.raw(), b.raw(), raw)) {
            return std::nullopt;
        }
        return Fixed<P, Raw, Tag>(raw, a.precision());
    }

    template<std::uint8_t A, std::uint8_t B, FixedRep Raw> requires details::FixedMultipliable<A, B>
    [[nodiscard]]
    constexpr std::optional<FixedProduct<A, B, Raw>> checked_mul(const Fixed<A, Raw> a, const Fixed<B, Raw> b) noexcept {
        const unsigned precision = a.precision() + b.precision();
        Raw raw = 0;
        if (precision >= DYNAMIC_PRECISION || !detail::checked_mul(a.raw(), b.raw(), raw)) {
            return std::nullopt;
        }
        return FixedProduct<A, B, Raw>(raw, static_cast<FixedPrecision>(precision));
    }

    template<std::uint8_t P, FixedRep Raw, typename Tag>
    [[nodiscard]]
    constexpr std::optional<Fixed<P, Raw, Tag>> checked_mul(const Fixed<P, Raw, Tag> a, const std::type_identity_t<Raw> count) noexcept {
        Raw raw = 0;
        if (!detail::checked_mul(a.raw(), count, raw)) {
            return std::nullopt;
        }
        return Fixed<P, Raw, Tag>(raw, a.precision());
    }

    namespace details {
        // Moves `value` from precision `from` to `to`, or returns false when it does not fit.
        // An out parameter rather than an optional: rescale() wrapping one optional in another
        // made a Fixed<> rescale 4x slower, as the copies stall store forwarding.
        template<FixedRep Raw>
        constexpr bool rescale_value(Raw& value, const FixedPrecision from, const FixedPrecision to) noexcept {
            FixedValue raw = magnitude(value);
            if (!rescale_raw(raw, from, to)) {
                return false;
            }
            if constexpr (std::signed_integral<Raw>) {
                const auto result = with_sign<Raw>(raw, value < 0);
                if (!result) {
                    return false;
                }
                value = *result;
            } else {
                value = raw;
            }
            return true;
        }
    }

    // The same value at precision R: exact when R is finer, rounded half away from zero when
    // coarser. Nothing when the finer value does not fit.
    template<std::uint8_t R, std::uint8_t P, FixedRep Raw, typename Tag> requires (P != DYNAMIC_PRECISION && R != DYNAMIC_PRECISION)
    [[nodiscard]]
    constexpr std::optional<Fixed<R, Raw, Tag>> rescale(const Fixed<P, Raw, Tag> value) noexcept {
        Raw raw = value.raw();
        if (!details::rescale_value(raw, P, R)) {
            return std::nullopt;
        }
        return Fixed<R, Raw, Tag>(raw, R);
    }

    // The same value at `precision`, as above; nothing for the DYNAMIC_PRECISION sentinel.
    template<FixedRep Raw, typename Tag>
    [[nodiscard]]
    constexpr std::optional<Fixed<DYNAMIC_PRECISION, Raw, Tag>> rescale(const Fixed<DYNAMIC_PRECISION, Raw, Tag> value, const FixedPrecision precision) noexcept {
        if (precision == DYNAMIC_PRECISION) {
            return std::nullopt;
        }
        Raw raw = value.raw();
        if (!details::rescale_value(raw, value.precision(), precision)) {
            return std::nullopt;
        }
        return Fixed<DYNAMIC_PRECISION, Raw, Tag>(raw, precision);
    }
}