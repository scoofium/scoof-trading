#pragma once

#include <algorithm>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <optional>

#include "model/domain/Price.h"
#include "model/domain/Quantity.h"
#include "tools/decimal/DynamicPrecision.h"
#include "tools/decimal/Fixed.h"
#include "tools/decimal/FixedValue.h"
#include "tools/decimal/details/MathUtils.h"

namespace scoof {
    struct MoneyTag;

    // An amount of money, signed: a notional, a fee, a profit or a loss. Its currency is the
    // context's, as a price's is its instrument's quote currency. Amounts add, subtract,
    // compare, and scale and divide by counts. The rules are Fixed's.
    template<std::uint8_t P = DYNAMIC_PRECISION>
    using Money = Fixed<P, SignedFixedValue, MoneyTag>;

    // The Money a Price<A> times a Quantity<B> makes: precision A + B, or dynamic for dynamic ones.
    template<std::uint8_t A, std::uint8_t B>
    using Notional = Money<A == DYNAMIC_PRECISION ? DYNAMIC_PRECISION : static_cast<std::uint8_t>(A + B)>;

    // The notional, or nothing when it or its precision is out of range.
    template<std::uint8_t A, std::uint8_t B> requires details::FixedMultipliable<A, B>
    [[nodiscard]]
    constexpr std::optional<Notional<A, B>> checked_mul(const Price<A> price, const Quantity<B> quantity) noexcept {
        const unsigned precision = price.precision() + quantity.precision();
        FixedValue product = 0;
        if (precision >= DYNAMIC_PRECISION || !details::checked_mul(details::magnitude(price.raw()), quantity.raw(), product)) {
            return std::nullopt;
        }
        const auto raw = details::with_sign<SignedFixedValue>(product, price.raw() < 0);
        if (!raw) {
            return std::nullopt;
        }
        return Notional<A, B>(*raw, static_cast<FixedPrecision>(precision));
    }

    // Exact: 65000.00 times 0.00150000 is 97.5000000000, at the sum of the two precisions;
    // rescale() it to the currency's. Overflow is a precondition violation, as for Fixed.
    template<std::uint8_t A, std::uint8_t B> requires details::FixedMultipliable<A, B>
    [[nodiscard]]
    constexpr Notional<A, B> operator*(const Price<A> price, const Quantity<B> quantity) noexcept {
        const unsigned precision = price.precision() + quantity.precision();
        assert(precision < DYNAMIC_PRECISION && "the notional's precision is out of range");
        assert(checked_mul(price, quantity).has_value() && "Price * Quantity overflowed");
        const FixedValue product = details::magnitude(price.raw()) * quantity.raw();
        const auto raw = static_cast<SignedFixedValue>(product);
        return Notional<A, B>(price.raw() < 0 ? details::wrapping_sub<SignedFixedValue>(0, raw) : raw, static_cast<FixedPrecision>(precision));
    }

    template<std::uint8_t A, std::uint8_t B> requires details::FixedMultipliable<A, B>
    [[nodiscard]]
    constexpr Notional<A, B> operator*(const Quantity<B> quantity, const Price<A> price) noexcept {
        return price * quantity;
    }

    // The price at which `quantity` makes `notional`, the inverse of the product above: the
    // average price of fills, at `precision`, rounded half away from zero. Nothing for a zero
    // quantity, a notional coarser than the quantity, or a result out of range.
    [[nodiscard]]
    constexpr std::optional<Price<>> average_price(const Money<> notional, const Quantity<> quantity, const FixedPrecision precision) noexcept {
        if (quantity.raw() == 0 || notional.precision() < quantity.precision() || precision >= DYNAMIC_PRECISION) {
            return std::nullopt;
        }
        // notional / quantity is at the difference of their precisions; more digits scale it up.
        const auto base = static_cast<FixedPrecision>(notional.precision() - quantity.precision());
        if (precision < base) {
            const auto exact = average_price(notional, quantity, base);
            return exact ? rescale(*exact, precision) : std::nullopt;
        }
        const std::size_t extra = precision - base;
        if (extra >= std::size(details::POW10_U64)) {
            return std::nullopt;
        }
        const auto raw = details::mul_div_rounded(notional.raw(), details::POW10_U64[extra], quantity.raw());
        if (!raw) {
            return std::nullopt;
        }
        return Price<>(*raw, precision);
    }

    // `a` plus `b`, at the finer of their precisions, as venues send fees at varying ones;
    // nothing when it does not fit.
    [[nodiscard]]
    constexpr std::optional<Money<>> checked_add_finer(const Money<> a, const Money<> b) noexcept {
        const FixedPrecision precision = std::max(a.precision(), b.precision());
        const auto finer_a = rescale(a, precision);
        const auto finer_b = rescale(b, precision);
        return finer_a && finer_b ? checked_add(*finer_a, *finer_b) : std::nullopt;
    }
}
