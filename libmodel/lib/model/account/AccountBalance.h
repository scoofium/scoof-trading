#pragma once

#include <optional>

#include "model/domain/Currency.h"
#include "model/domain/Money.h"
#include "tools/decimal/FixedValue.h"

namespace scoof {
    // What an account holds of one currency: the total, the part locked (in open orders, or as
    // margin), and the part free to use, with total = locked + free.
    //
    // The amounts are Money at the currency's precision. Locked is never negative; total and
    // free may be, e.g. a margin account that owes more than it holds. Built only through
    // from_total_locked() and from_free_locked(), which check all that, so every instance holds
    // the identity, and free() cannot overflow.
    class AccountBalance final {
    public:
        // From the total and the locked part, as most venues report a margin balance.
        [[nodiscard]]
        static constexpr std::optional<AccountBalance> from_total_locked(const Currency& currency, const Money<> total, const Money<> locked) noexcept {
            if (!valid(currency, total, locked) || !checked_sub(total, locked)) {
                return std::nullopt;
            }
            return AccountBalance(currency, total.raw(), locked.raw());
        }

        // From the free and the locked part, as e.g. Binance reports a spot balance.
        [[nodiscard]]
        static constexpr std::optional<AccountBalance> from_free_locked(const Currency& currency, const Money<> free, const Money<> locked) noexcept {
            if (!valid(currency, free, locked)) {
                return std::nullopt;
            }
            const auto total = checked_add(free, locked);
            if (!total) {
                return std::nullopt;
            }
            return AccountBalance(currency, total->raw(), locked.raw());
        }

        [[nodiscard]]
        constexpr const Currency& currency() const noexcept {
            return _currency;
        }

        [[nodiscard]]
        constexpr Money<> total() const noexcept {
            return Money<>(_total, _currency.precision());
        }

        [[nodiscard]]
        constexpr Money<> locked() const noexcept {
            return Money<>(_locked, _currency.precision());
        }

        [[nodiscard]]
        constexpr Money<> free() const noexcept {
            return total() - locked();
        }

        friend constexpr bool operator==(const AccountBalance&, const AccountBalance&) noexcept = default;

    private:
        constexpr AccountBalance(const Currency& currency, const SignedFixedValue total, const SignedFixedValue locked) noexcept:
            _currency(currency),
            _total(total),
            _locked(locked) {}

        // Both amounts at the currency's precision, and nothing locked below zero.
        static constexpr bool valid(const Currency& currency, const Money<> amount, const Money<> locked) noexcept {
            return amount.precision() == currency.precision()
                && locked.precision() == currency.precision()
                && locked.raw() >= 0;
        }

        // Raw values at the currency's precision rather than Money<>, which would repeat the
        // precision in each: 40 bytes instead of 56.
        Currency _currency;
        SignedFixedValue _total;
        SignedFixedValue _locked;
    };
}
