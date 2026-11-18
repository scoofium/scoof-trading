#pragma once

#include <cassert>
#include <cstdint>
#include <optional>

#include "model/domain/Price.h"
#include "model/domain/Quantity.h"
#include "tools/decimal/DynamicPrecision.h"
#include "tools/decimal/Fixed.h"
#include "tools/decimal/FixedCast.h"
#include "tools/decimal/FixedScaled.h"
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

    // An amount of a coin as the Money of that coin, as a pair's base currency is both what is
    // held and traded and a balance: what is bought, held or locked of it. Nothing past the
    // signed maximum, which a quantity may reach and money may not.
    [[nodiscard]]
    constexpr std::optional<Money<>> as_money(const Quantity<> quantity) noexcept {
        return checked_fixed_cast<Money<>>(quantity);
    }

    // What `quantity` at `price` comes to at `precision`, rounded half away from zero once:
    // a notional in its currency's precision, exact on the way, where Price * Quantity at the
    // sum of their precisions may overflow before it is rescaled. Nothing out of range.
    [[nodiscard]]
    constexpr std::optional<Money<>> notional_at(const Price<> price, const Quantity<> quantity, const FixedPrecision precision) noexcept {
        return product_at<Money<>>(precision, price, quantity);
    }

    // The price at which `quantity` makes `notional`, the inverse of the product above: the
    // average price of fills, at `precision`, rounded half away from zero once, whatever the
    // precisions of the two. Nothing for a zero quantity, or a result out of range.
    [[nodiscard]]
    constexpr std::optional<Price<>> average_price(const Money<> notional, const Quantity<> quantity, const FixedPrecision precision) noexcept {
        return quotient_at<Price<>>(precision, notional, quantity);
    }
}
