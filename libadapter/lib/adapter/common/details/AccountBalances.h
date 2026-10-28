#pragma once

#include <cstddef>
#include <iterator>
#include <optional>
#include <string_view>

#include "adapter/common/details/Decimals.h"
#include "model/account/AccountBalance.h"
#include "model/domain/Currencies.h"
#include "model/domain/Money.h"
#include "tools/decimal/details/MathUtils.h"

namespace scoof::adapter::details {
    // `value` at `precision`, toward zero if it is finer: an amount held is never rounded up to
    // more than is there. Nothing if it does not fit.
    [[nodiscard]]
    inline std::optional<Money<>> amount_at(const Decimal value, const FixedPrecision precision) noexcept {
        if (value.precision() <= precision) {
            return rescale(to_money(value), precision);
        }
        // A factor past 10^18 would not fit the signed raw, and would leave nothing anyway.
        const std::size_t drop = value.precision() - precision;
        const SignedFixedValue raw = drop <= 18 ? value.raw() / static_cast<SignedFixedValue>(scoof::details::POW10_U64[drop]) : 0;
        return Money<>(raw, precision);
    }

    // What the account holds of `coin`, `total` of it, `locked` of that in orders, as the
    // model's balance at the precision `currencies` know it at. Nothing for a coin they do not
    // know, which no instrument loaded has, without a total, or with amounts that do not fit;
    // nothing locked when the venue does not say.
    [[nodiscard]]
    inline std::optional<AccountBalance> to_balance(const Currencies& currencies, const std::string_view coin, const std::optional<Decimal> total,
                                                    const std::optional<Decimal> locked) noexcept {
        const Currency* currency = currencies.find(coin);
        if (currency == nullptr || !total) {
            return std::nullopt;
        }
        const auto held = amount_at(*total, currency->precision());
        const auto in_orders = locked ? amount_at(*locked, currency->precision()) : std::optional(Money<>(0, currency->precision()));
        return held && in_orders ? AccountBalance::from_total_locked(*currency, *held, *in_orders) : std::nullopt;
    }
}
