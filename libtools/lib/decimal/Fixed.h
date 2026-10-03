#pragma once

#include <cassert>
#include <compare>
#include <concepts>
#include <cstdint>
#include <limits>
#include <optional>
#include <string_view>

#include "details/FixedBase.h"
#include "details/MathUtils.h"
#include "FixedValue.h"
#include "decimal/DynamicPrecision.h"

namespace scoof {
    template<std::uint8_t P = DYNAMIC_PRECISION>
    class Fixed final: public details::FixedBase<P> {
    public:
        using details::FixedBase<P>::FixedBase;
            
        template<std::floating_point F>
        [[nodiscard]]
        static constexpr std::optional<Fixed<P>> from(const F price) noexcept requires (P != DYNAMIC_PRECISION) {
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

            return Fixed<P>(static_cast<std::uint64_t>(ticks), P);
        }

        [[nodiscard]]
        static constexpr std::optional<Fixed<P>> from(std::string_view price, std::uint8_t precision) noexcept requires (P == DYNAMIC_PRECISION) {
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
                return Fixed<P>(raw + (round_up ? 1 : 0), precision);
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

            return Fixed<P>(raw, precision);
        }
    };

    template <std::uint8_t P = DYNAMIC_PRECISION>
    Fixed(FixedValue, FixedPrecision) -> Fixed<DYNAMIC_PRECISION>;

    // Arithmetic
    //
    // Fixed values of one type and precision add, subtract and compare; a Fixed<P> never mixes
    // with a Fixed<Q>, so a price cannot meet a quantity by accident: rescale() one of them
    // first. A Fixed<> carries its precision at run time, so for it equal precisions are a
    // precondition instead, checked by assert. Multiplying two values is exact and adds their
    // precisions: price (2) times quantity (8) is a notional at 10.
    //
    // The operators are unchecked, like the built-in unsigned ones: a result outside the raw
    // range, or below zero, is a precondition violation, caught by assert in debug builds. The
    // checked_ functions report it instead, as from() does, for values from outside.

    // The result of multiplying a Fixed<A> by a Fixed<B>.
    template<std::uint8_t A, std::uint8_t B>
    using FixedProduct = Fixed<A == DYNAMIC_PRECISION ? DYNAMIC_PRECISION : static_cast<std::uint8_t>(A + B)>;

    namespace details {
        // Static precisions multiply into one that is static too; dynamic ones only with each other.
        template<std::uint8_t A, std::uint8_t B>
        concept FixedMultipliable = (A == DYNAMIC_PRECISION && B == DYNAMIC_PRECISION)
            || (A != DYNAMIC_PRECISION && B != DYNAMIC_PRECISION && A + B < DYNAMIC_PRECISION);

        template<std::uint8_t A, std::uint8_t B>
        constexpr FixedPrecision product_precision(const Fixed<A> a, const Fixed<B> b) noexcept {
            const unsigned precision = a.precision() + b.precision();
            assert(precision < DYNAMIC_PRECISION && "the product's precision is out of range");
            return static_cast<FixedPrecision>(precision);
        }
    }

    // Equal when both the raw value and the precision are: 1.5 at precision 1 is not 1.50 at
    // precision 2. Unlike ordering, this never asserts, so mixed Fixed<> values can be searched.
    template<std::uint8_t P>
    [[nodiscard]]
    constexpr bool operator==(const Fixed<P> a, const Fixed<P> b) noexcept {
        return a.raw() == b.raw() && a.precision() == b.precision();
    }

    template<std::uint8_t P>
    [[nodiscard]]
    constexpr std::strong_ordering operator<=>(const Fixed<P> a, const Fixed<P> b) noexcept {
        assert(a.precision() == b.precision() && "ordering Fixed values of different precisions");
        return a.raw() <=> b.raw();
    }

    template<std::uint8_t P>
    [[nodiscard]]
    constexpr Fixed<P> operator+(const Fixed<P> a, const Fixed<P> b) noexcept {
        assert(a.precision() == b.precision() && "adding Fixed values of different precisions");
        assert(a.raw() <= std::numeric_limits<FixedValue>::max() - b.raw() && "Fixed addition overflowed");
        return Fixed<P>(a.raw() + b.raw(), a.precision());
    }

    template<std::uint8_t P>
    [[nodiscard]]
    constexpr Fixed<P> operator-(const Fixed<P> a, const Fixed<P> b) noexcept {
        assert(a.precision() == b.precision() && "subtracting Fixed values of different precisions");
        assert(a.raw() >= b.raw() && "Fixed subtraction went below zero");
        return Fixed<P>(a.raw() - b.raw(), a.precision());
    }

    template<std::uint8_t P>
    constexpr Fixed<P>& operator+=(Fixed<P>& a, const Fixed<P> b) noexcept {
        return a = a + b;
    }

    template<std::uint8_t P>
    constexpr Fixed<P>& operator-=(Fixed<P>& a, const Fixed<P> b) noexcept {
        return a = a - b;
    }

    // Exact: the precision of the product is the sum of the two.
    template<std::uint8_t A, std::uint8_t B> requires details::FixedMultipliable<A, B>
    [[nodiscard]]
    constexpr FixedProduct<A, B> operator*(const Fixed<A> a, const Fixed<B> b) noexcept {
        assert((b.raw() == 0 || a.raw() <= std::numeric_limits<FixedValue>::max() / b.raw()) && "Fixed multiplication overflowed");
        return FixedProduct<A, B>(a.raw() * b.raw(), details::product_precision(a, b));
    }

    // Scales by a count, e.g. a lot size by a number of lots; the precision stays.
    template<std::uint8_t P>
    [[nodiscard]]
    constexpr Fixed<P> operator*(const Fixed<P> a, const std::uint64_t count) noexcept {
        assert((count == 0 || a.raw() <= std::numeric_limits<FixedValue>::max() / count) && "Fixed multiplication overflowed");
        return Fixed<P>(a.raw() * count, a.precision());
    }

    template<std::uint8_t P>
    [[nodiscard]]
    constexpr Fixed<P> operator*(const std::uint64_t count, const Fixed<P> a) noexcept {
        return a * count;
    }

    // Divides by a count at the same precision, rounding half up as from() does: the mid of
    // 1.00 and 1.03 is 1.02. `divisor` must not be zero.
    template<std::uint8_t P>
    [[nodiscard]]
    constexpr Fixed<P> operator/(const Fixed<P> a, const std::uint64_t divisor) noexcept {
        assert(divisor != 0 && "Fixed division by zero");
        return Fixed<P>(detail::divide_half_up(a.raw(), divisor), a.precision());
    }

    template<std::uint8_t P>
    [[nodiscard]]
    constexpr std::optional<Fixed<P>> checked_add(const Fixed<P> a, const Fixed<P> b) noexcept {
        FixedValue raw = 0;
        if (a.precision() != b.precision() || !detail::checked_add(a.raw(), b.raw(), raw)) {
            return std::nullopt;
        }
        return Fixed<P>(raw, a.precision());
    }

    // Nothing when `b` is greater than `a`, as there are no negative values.
    template<std::uint8_t P>
    [[nodiscard]]
    constexpr std::optional<Fixed<P>> checked_sub(const Fixed<P> a, const Fixed<P> b) noexcept {
        FixedValue raw = 0;
        if (a.precision() != b.precision() || !detail::checked_sub(a.raw(), b.raw(), raw)) {
            return std::nullopt;
        }
        return Fixed<P>(raw, a.precision());
    }

    template<std::uint8_t A, std::uint8_t B> requires details::FixedMultipliable<A, B>
    [[nodiscard]]
    constexpr std::optional<FixedProduct<A, B>> checked_mul(const Fixed<A> a, const Fixed<B> b) noexcept {
        const unsigned precision = a.precision() + b.precision();
        FixedValue raw = 0;
        if (precision >= DYNAMIC_PRECISION || !detail::checked_mul(a.raw(), b.raw(), raw)) {
            return std::nullopt;
        }
        return FixedProduct<A, B>(raw, static_cast<FixedPrecision>(precision));
    }

    template<std::uint8_t P>
    [[nodiscard]]
    constexpr std::optional<Fixed<P>> checked_mul(const Fixed<P> a, const std::uint64_t count) noexcept {
        FixedValue raw = 0;
        if (!detail::checked_mul(a.raw(), count, raw)) {
            return std::nullopt;
        }
        return Fixed<P>(raw, a.precision());
    }

    namespace details {
        // Moves `raw` from precision `from` to `to`: exact when adding digits, which can
        // overflow and then returns false, and rounded half up when dropping them, which cannot.
        // An out parameter rather than an optional, so the callers build only one optional.
        constexpr bool rescale_raw(FixedValue& raw, const FixedPrecision from, const FixedPrecision to) noexcept {
            if (to >= from) {
                return detail::scale_by_pow10<true>(raw, to - from);
            }
            raw = detail::drop_digits_half_up(raw, from - to);
            return true;
        }
    }

    // The same value at precision R: exact when R is finer, rounded half up when coarser.
    // Nothing when the finer value does not fit.
    template<std::uint8_t R, std::uint8_t P> requires (P != DYNAMIC_PRECISION && R != DYNAMIC_PRECISION)
    [[nodiscard]]
    constexpr std::optional<Fixed<R>> rescale(const Fixed<P> value) noexcept {
        FixedValue raw = value.raw();
        if (!details::rescale_raw(raw, P, R)) {
            return std::nullopt;
        }
        return Fixed<R>(raw, R);
    }

    // The same value at `precision`, as above; nothing for the DYNAMIC_PRECISION sentinel.
    [[nodiscard]]
    constexpr std::optional<Fixed<>> rescale(const Fixed<> value, const FixedPrecision precision) noexcept {
        if (precision == DYNAMIC_PRECISION) {
            return std::nullopt;
        }
        FixedValue raw = value.raw();
        if (!details::rescale_raw(raw, value.precision(), precision)) {
            return std::nullopt;
        }
        return Fixed<>(raw, precision);
    }
}