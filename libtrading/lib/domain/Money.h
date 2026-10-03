#pragma once

#include <cassert>
#include <cstdint>
#include <optional>

#include "decimal/DynamicPrecision.h"
#include "decimal/Fixed.h"
#include "Price.h"
#include "Quantity.h"
#include "SignedDecimal.h"

namespace scoof {
    struct MoneyTag;

    // An amount of money, signed: a notional, a fee, a profit or a loss. Its currency is the
    // context's, as a price's is its instrument's quote currency. Amounts add, subtract,
    // compare, and scale and divide by counts. See SignedDecimal for the rules.
    template<std::uint8_t P = DYNAMIC_PRECISION>
    using Money = SignedDecimal<MoneyTag, P>;

    // The Money a Price<A> times a Quantity<B> makes: precision A + B, or dynamic for dynamic ones.
    template<std::uint8_t A, std::uint8_t B>
    using Notional = Money<A == DYNAMIC_PRECISION ? DYNAMIC_PRECISION : static_cast<std::uint8_t>(A + B)>;

    namespace details {
        // The notional's raw value and precision, or nothing when either is out of range.
        template<std::uint8_t A, std::uint8_t B>
        constexpr std::optional<Notional<A, B>> notional(const Price<A> price, const Quantity<B> quantity) noexcept {
            const unsigned precision = price.precision() + quantity.precision();
            FixedValue product = 0;
            if (precision >= DYNAMIC_PRECISION || !detail::checked_mul(magnitude(price.raw()), quantity.raw(), product)) {
                return std::nullopt;
            }
            const auto raw = with_sign(product, price.raw() < 0);
            if (!raw) {
                return std::nullopt;
            }
            return Notional<A, B>(*raw, static_cast<FixedPrecision>(precision));
        }
    }

    // Exact: 65000.00 times 0.00150000 is 97.5000000000, at the sum of the two precisions;
    // rescale() it to the currency's. Overflow is a precondition violation, as for Fixed.
    template<std::uint8_t A, std::uint8_t B> requires details::FixedMultipliable<A, B>
    [[nodiscard]]
    constexpr Notional<A, B> operator*(const Price<A> price, const Quantity<B> quantity) noexcept {
        assert(price.precision() + quantity.precision() < DYNAMIC_PRECISION && "the notional's precision is out of range");
        // Not details::notional(), whose range checks would cost a branch each in release builds.
        const FixedValue product = details::magnitude(price.raw()) * quantity.raw();
        assert(details::notional(price, quantity).has_value() && "Price * Quantity overflowed");
        const auto raw = static_cast<SignedValue>(product);
        return Notional<A, B>(price.raw() < 0 ? -raw : raw, static_cast<FixedPrecision>(price.precision() + quantity.precision()));
    }

    template<std::uint8_t A, std::uint8_t B> requires details::FixedMultipliable<A, B>
    [[nodiscard]]
    constexpr Notional<A, B> operator*(const Quantity<B> quantity, const Price<A> price) noexcept {
        return price * quantity;
    }

    template<std::uint8_t A, std::uint8_t B> requires details::FixedMultipliable<A, B>
    [[nodiscard]]
    constexpr std::optional<Notional<A, B>> checked_mul(const Price<A> price, const Quantity<B> quantity) noexcept {
        return details::notional(price, quantity);
    }
}
