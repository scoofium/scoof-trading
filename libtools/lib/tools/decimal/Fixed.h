#pragma once

#include <algorithm>
#include <cassert>
#include <charconv>
#include <compare>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <format>
#include <iterator>
#include <limits>
#include <optional>
#include <string_view>
#include <system_error>
#include <type_traits>
#include <utility>

#include "tools/decimal/DynamicPrecision.h"
#include "tools/decimal/FixedValue.h"
#include "tools/decimal/details/FixedBase.h"
#include "tools/decimal/details/MathUtils.h"
#include "tools/decimal/details/Parse.h"

namespace scoof {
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

        // The nearest value to `value`, rounding half away from zero. Nothing for NaN,
        // infinities, values outside the range, and negative values when Raw is unsigned.
        template<std::floating_point F>
        [[nodiscard]]
        static constexpr std::optional<Fixed> from(const F value) noexcept requires (P != DYNAMIC_PRECISION) {
            // NaN is not below zero, and scale_floating rejects it.
            const bool negative = std::signed_integral<Raw> && value < 0;
            return make(details::scale_floating<P>(negative ? -value : value), negative, P);
        }

        // Parses digits with an optional fraction, e.g. "123.45", rounding the digits beyond
        // `precision` half away from zero. A signed Fixed also takes a leading '-'.
        [[nodiscard]]
        static constexpr std::optional<Fixed> from(std::string_view text, const FixedPrecision precision) noexcept requires (P == DYNAMIC_PRECISION) {
            const bool negative = std::signed_integral<Raw> && text.starts_with('-');
            if (negative) {
                text.remove_prefix(1);
            }
            return make(details::parse_magnitude(text, precision), negative, precision);
        }

    private:
        // The range of parsed and converted values is symmetric, without the signed minimum,
        // so that negating one cannot overflow.
        static constexpr std::optional<Fixed> make(const std::optional<FixedValue> magnitude, const bool negative, const FixedPrecision precision) noexcept {
            if (!magnitude || *magnitude > static_cast<FixedValue>(std::numeric_limits<Raw>::max())) {
                return std::nullopt;
            }
            const auto raw = details::with_sign<Raw>(*magnitude, negative);
            if (!raw) {
                return std::nullopt;
            }
            return Fixed(*raw, precision);
        }
    };

    Fixed(FixedValue, FixedPrecision) -> Fixed<DYNAMIC_PRECISION>;

    // A Fixed that goes below zero.
    template<std::uint8_t P = DYNAMIC_PRECISION>
    using SignedFixed = Fixed<P, SignedFixedValue>;

    // The result of multiplying a Fixed<A> by a Fixed<B>: exact, at the sum of the precisions.
    template<std::uint8_t A, std::uint8_t B, FixedRep Raw = FixedValue>
    using FixedProduct = Fixed<details::PRODUCT_PRECISION<A, B>, Raw>;

    // A count to scale or divide a Fixed by: any integer but bool.
    template<typename I>
    concept FixedCount = std::integral<I> && !std::same_as<I, bool>;

    // Arithmetic
    //
    // Values of one type add, subtract and compare; a Fixed<P> never mixes with a Fixed<Q>, nor
    // a signed one with an unsigned one: rescale() first. A Fixed<> carries its precision at run
    // time, and venues give values of one kind at varying ones (fees, limits finer than a
    // step), so its values compare by value at any precisions, exactly, and checked_add() and
    // checked_sub() work at the finer of the two; the operators + and - take values of one
    // precision, a precondition checked by assert, as their result would otherwise change
    // precision unseen. Multiplying two untagged values is exact and adds their precisions:
    // price (2) times quantity (8) is a notional at 10.
    //
    // The operators are unchecked, like the built-in ones: a result outside the range (for an
    // unsigned Fixed, below zero), or a count the raw type cannot hold, such as a negative one
    // for an unsigned Fixed, is a precondition violation, caught by assert in debug builds. The
    // checked_ functions report it instead, as from() does, for values from outside.

    // How Fixed<P> values order: strongly at one static precision, where equal values are the
    // same digits; weakly for a Fixed<>, where 1.5 and 1.50 are equal but write apart.
    template<std::uint8_t P>
    using FixedOrdering = std::conditional_t<P == DYNAMIC_PRECISION, std::weak_ordering, std::strong_ordering>;

    // Equal when the values are, whatever the precisions: 1.5 at precision 1 is 1.50 at
    // precision 2. identical() tells them apart.
    template<std::uint8_t P, FixedRep Raw, typename Tag>
    [[nodiscard]]
    constexpr bool operator==(const Fixed<P, Raw, Tag> a, const Fixed<P, Raw, Tag> b) noexcept {
        return details::compare_values(a.raw(), a.precision(), b.raw(), b.precision()) == 0;
    }

    // By value, exactly, at any precisions; at one, as cheap as comparing the raw values.
    template<std::uint8_t P, FixedRep Raw, typename Tag>
    [[nodiscard]]
    constexpr FixedOrdering<P> operator<=>(const Fixed<P, Raw, Tag> a, const Fixed<P, Raw, Tag> b) noexcept {
        return details::compare_values(a.raw(), a.precision(), b.raw(), b.precision());
    }

    // Whether `a` and `b` are the same digits: the same value at the same precision, which
    // to_chars() writes alike. 1.5 equals 1.50, but is not identical to it. For what the
    // precision itself means, such as an instrument's steps, whose precisions are its prices'
    // and sizes'.
    template<std::uint8_t P, FixedRep Raw, typename Tag>
    [[nodiscard]]
    constexpr bool identical(const Fixed<P, Raw, Tag> a, const Fixed<P, Raw, Tag> b) noexcept {
        return a.raw() == b.raw() && a.precision() == b.precision();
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
        return Fixed<P, Raw, Tag>(details::wrapping_sub<Raw>(0, a.raw()), a.precision());
    }

    // The value without its sign. The minimum, whose negation does not fit, is a precondition
    // violation, as for unary minus.
    template<std::uint8_t P, FixedRep Raw, typename Tag> requires std::signed_integral<Raw>
    [[nodiscard]]
    constexpr Fixed<P, Raw, Tag> abs(const Fixed<P, Raw, Tag> a) noexcept {
        return a.raw() < 0 ? -a : a;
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
    template<std::uint8_t P, FixedRep Raw, typename Tag, FixedCount I>
    [[nodiscard]]
    constexpr Fixed<P, Raw, Tag> operator*(const Fixed<P, Raw, Tag> a, const I count) noexcept {
        assert(std::in_range<Raw>(count) && "Fixed count out of the raw range");
        const auto n = static_cast<Raw>(count);
        assert(details::mul_fits(a.raw(), n) && "Fixed multiplication overflowed");
        return Fixed<P, Raw, Tag>(details::wrapping_mul(a.raw(), n), a.precision());
    }

    template<std::uint8_t P, FixedRep Raw, typename Tag, FixedCount I>
    [[nodiscard]]
    constexpr Fixed<P, Raw, Tag> operator*(const I count, const Fixed<P, Raw, Tag> a) noexcept {
        return a * count;
    }

    // Divides by a count at the same precision, rounding half away from zero as from() does:
    // the mid of 1.00 and 1.03 is 1.02, and of -1.00 and -1.03 is -1.02. `divisor` must not be zero.
    template<std::uint8_t P, FixedRep Raw, typename Tag, FixedCount I>
    [[nodiscard]]
    constexpr Fixed<P, Raw, Tag> operator/(const Fixed<P, Raw, Tag> a, const I divisor) noexcept {
        assert(divisor != 0 && "Fixed division by zero");
        assert(std::in_range<Raw>(divisor) && "Fixed count out of the raw range");
        const auto quotient = details::divide_rounded(a.raw(), static_cast<Raw>(divisor));
        assert(quotient.has_value() && "Fixed division overflowed"); // only the minimum by -1
        // Not value_or(), whose select would slow loops down: *quotient holds a value either way.
        return Fixed<P, Raw, Tag>(*quotient, a.precision());
    }

    // At the finer of the two precisions, exactly: 1.50 plus 0.025 is 1.525. Nothing when the
    // result, or either value at that precision, is out of range.
    template<std::uint8_t P, FixedRep Raw, typename Tag>
    [[nodiscard]]
    constexpr std::optional<Fixed<P, Raw, Tag>> checked_add(const Fixed<P, Raw, Tag> a, const Fixed<P, Raw, Tag> b) noexcept {
        const FixedPrecision precision = std::max(a.precision(), b.precision());
        Raw x = a.raw();
        Raw y = b.raw();
        Raw raw = 0;
        if (!details::rescale_value(x, a.precision(), precision) || !details::rescale_value(y, b.precision(), precision) || !details::checked_add(x, y, raw)) {
            return std::nullopt;
        }
        return Fixed<P, Raw, Tag>(raw, precision);
    }

    // At the finer of the two precisions, as checked_add(). Nothing when out of range; for an
    // unsigned Fixed, when `b` is greater than `a`.
    template<std::uint8_t P, FixedRep Raw, typename Tag>
    [[nodiscard]]
    constexpr std::optional<Fixed<P, Raw, Tag>> checked_sub(const Fixed<P, Raw, Tag> a, const Fixed<P, Raw, Tag> b) noexcept {
        const FixedPrecision precision = std::max(a.precision(), b.precision());
        Raw x = a.raw();
        Raw y = b.raw();
        Raw raw = 0;
        if (!details::rescale_value(x, a.precision(), precision) || !details::rescale_value(y, b.precision(), precision) || !details::checked_sub(x, y, raw)) {
            return std::nullopt;
        }
        return Fixed<P, Raw, Tag>(raw, precision);
    }

    template<std::uint8_t A, std::uint8_t B, FixedRep Raw> requires details::FixedMultipliable<A, B>
    [[nodiscard]]
    constexpr std::optional<FixedProduct<A, B, Raw>> checked_mul(const Fixed<A, Raw> a, const Fixed<B, Raw> b) noexcept {
        const unsigned precision = a.precision() + b.precision();
        Raw raw = 0;
        if (precision >= DYNAMIC_PRECISION || !details::checked_mul(a.raw(), b.raw(), raw)) {
            return std::nullopt;
        }
        return FixedProduct<A, B, Raw>(raw, static_cast<FixedPrecision>(precision));
    }

    // Nothing when the product is out of range, or the count is, e.g. negative for an unsigned Fixed.
    template<std::uint8_t P, FixedRep Raw, typename Tag, FixedCount I>
    [[nodiscard]]
    constexpr std::optional<Fixed<P, Raw, Tag>> checked_mul(const Fixed<P, Raw, Tag> a, const I count) noexcept {
        Raw raw = 0;
        if (!std::in_range<Raw>(count) || !details::checked_mul(a.raw(), static_cast<Raw>(count), raw)) {
            return std::nullopt;
        }
        return Fixed<P, Raw, Tag>(raw, a.precision());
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
        return Fixed<R, Raw, Tag>(raw);
    }

    // The same value at `precision`, as above; nothing for the DYNAMIC_PRECISION sentinel.
    template<FixedRep Raw, typename Tag>
    [[nodiscard]]
    constexpr std::optional<Fixed<DYNAMIC_PRECISION, Raw, Tag>> rescale(const Fixed<DYNAMIC_PRECISION, Raw, Tag> value, const FixedPrecision precision) noexcept {
        Raw raw = value.raw();
        if (precision == DYNAMIC_PRECISION || !details::rescale_value(raw, value.precision(), precision)) {
            return std::nullopt;
        }
        return Fixed<DYNAMIC_PRECISION, Raw, Tag>(raw, precision);
    }

    // Text
    //
    // The most characters to_chars() writes for any Fixed: a sign, "0." and the largest
    // precision's fraction digits.
    inline constexpr std::size_t FIXED_CHARS_MAX = 3 + DYNAMIC_PRECISION - 1;

    // Writes exactly precision() fraction digits, so that values equal as Fixed read alike:
    // 123.45, 1.50, -0.05, or 7 at precision 0. std::errc::value_too_large, with ptr at `last`,
    // when the value does not fit in [first, last); FIXED_CHARS_MAX characters always do.
    template<std::uint8_t P, FixedRep Raw, typename Tag>
    constexpr std::to_chars_result to_chars(char* first, char* last, const Fixed<P, Raw, Tag> value) noexcept {
        char digits[std::numeric_limits<FixedValue>::digits10 + 1]{};
        char* const digits_end = std::to_chars(digits, digits + std::size(digits), details::magnitude(value.raw())).ptr;
        const std::size_t count = static_cast<std::size_t>(digits_end - digits);
        const std::size_t precision = value.precision();
        bool negative = false;
        if constexpr (std::signed_integral<Raw>) {
            negative = value.raw() < 0;
        }

        // The digits before the point; when there are none, a 0 is written and the fraction
        // starts with zeros instead.
        const std::size_t whole = count > precision ? count - precision : 0;
        const std::size_t size = (negative ? 1 : 0) + std::max<std::size_t>(whole, 1) + (precision == 0 ? 0 : 1 + precision);
        if (std::cmp_less(last - first, size)) {
            return {last, std::errc::value_too_large};
        }

        char* out = first;
        if (negative) {
            *out++ = '-';
        }
        if (whole == 0) {
            *out++ = '0';
        } else {
            out = std::copy_n(digits, whole, out);
        }
        if (precision != 0) {
            *out++ = '.';
            out = std::fill_n(out, precision + whole - count, '0');
            out = std::copy(digits + whole, digits_end, out);
        }
        return {out, std::errc{}};
    }
}

// Formats as to_chars() writes, with the std::string_view options: width, fill and alignment.
template<std::uint8_t P, scoof::FixedRep Raw, typename Tag>
struct std::formatter<scoof::Fixed<P, Raw, Tag>>: std::formatter<std::string_view> {
    template<typename FormatContext>
    auto format(const scoof::Fixed<P, Raw, Tag> value, FormatContext& context) const {
        char buffer[scoof::FIXED_CHARS_MAX];
        const auto result = scoof::to_chars(buffer, buffer + std::size(buffer), value);
        return std::formatter<std::string_view>::format(std::string_view(buffer, result.ptr), context);
    }
};
