#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <type_traits>

#include "tools/decimal/DynamicFixed.h"
#include "tools/decimal/DynamicPrecision.h"
#include "tools/decimal/Fixed.h"
#include "tools/decimal/FixedValue.h"
#include "tools/decimal/details/MathUtils.h"
#include "tools/decimal/details/WideUnsigned.h"

// Values worked out at a precision: a product or a quotient of Fixed values, exact on the way,
// rounded once to the precision asked for. What a fee of a notional, a funding payment or an
// average price comes to, which multiplying first and rescaling after would round twice, or
// overflow in 64 bits at the sum of the precisions before rounding to a coarser one.
namespace scoof {
    namespace details {
        template<typename V>
        struct IsFixed: std::false_type {};

        template<std::uint8_t P, FixedRep Raw, typename Tag>
        struct IsFixed<Fixed<P, Raw, Tag>>: std::true_type {};

        // `numerator / divisor * 10^scale` as an R at `precision`, rounded half away from zero
        // once, below zero if `negative`. A numerator scaled beyond 256 bits makes a value
        // beyond any R, as only the numerator or the divisor is ever scaled, and a divisor
        // scaled beyond them one that rounds to zero.
        template<DynamicFixed R>
        [[nodiscard]]
        constexpr std::optional<R> rounded_at(WideUnsigned numerator, WideUnsigned divisor, const int scale, const bool negative, const FixedPrecision precision) noexcept {
            using Raw = typename DynamicFixedTraits<R>::Rep;
            if (precision == DYNAMIC_PRECISION || divisor.is_zero()) {
                return std::nullopt;
            }
            if (scale > 0 && !numerator.multiply_pow10(static_cast<std::size_t>(scale))) {
                return std::nullopt;
            }
            if (scale < 0 && !divisor.multiply_pow10(static_cast<std::size_t>(-scale))) {
                return R(0, precision);
            }
            // Most values fit a FixedValue throughout, and divide natively.
            const auto small_numerator = numerator.narrow();
            const auto small_divisor = divisor.narrow();
            const auto magnitude = small_numerator && small_divisor ? std::optional(divide_half_up(*small_numerator, *small_divisor)) : divide_half_up(numerator, divisor);
            const auto raw = magnitude ? with_sign<Raw>(*magnitude, negative) : std::nullopt;
            if (!raw) {
                return std::nullopt;
            }
            return R(*raw, precision);
        }
    }

    // Any Fixed, of any precision, raw type and tag.
    template<typename V>
    concept AnyFixed = details::IsFixed<V>::value;

    // The product of `factors` as an R at `precision`, rounded half away from zero once: exact
    // up to then whatever their precisions, kept in 256 bits. Two or three factors, of any
    // kinds, as the caller names what they make: a Price times a Quantity times a Rate is the
    // Money of a fee. Nothing when the result is out of R's range, or below zero for an
    // unsigned R, or `precision` is the DYNAMIC_PRECISION sentinel.
    template<DynamicFixed R, AnyFixed... Fs> requires (sizeof...(Fs) >= 2 && sizeof...(Fs) <= 3)
    [[nodiscard]]
    constexpr std::optional<R> product_at(const FixedPrecision precision, const Fs... factors) noexcept {
        details::WideUnsigned numerator(1);
        bool negative = false;
        int exact = 0;
        const auto take = [&](const auto factor) {
            // Three 64-bit factors are at most 192 bits, so that none overflows.
            static_cast<void>(numerator.multiply(details::magnitude(factor.raw())));
            negative = negative != details::is_negative(factor.raw());
            exact += factor.precision();
        };
        (take(factors), ...);
        return details::rounded_at<R>(numerator, details::WideUnsigned(1), precision - exact, negative, precision);
    }

    // `dividend / divisor` as an R at `precision`, rounded half away from zero once, exact up
    // to then whatever their precisions: the price at which a quantity makes a notional.
    // Nothing for a zero divisor, and as product_at().
    template<DynamicFixed R, AnyFixed A, AnyFixed B>
    [[nodiscard]]
    constexpr std::optional<R> quotient_at(const FixedPrecision precision, const A dividend, const B divisor) noexcept {
        // dividend / 10^a over divisor / 10^b, in units of 10^-precision: scaled by 10^(precision + b - a).
        const bool negative = details::is_negative(dividend.raw()) != details::is_negative(divisor.raw());
        const int scale = precision + divisor.precision() - dividend.precision();
        return details::rounded_at<R>(details::WideUnsigned(details::magnitude(dividend.raw())), details::WideUnsigned(details::magnitude(divisor.raw())), scale, negative, precision);
    }
}
