#pragma once
#include <unordered_map>
#include <iosfwd>

#include "Currency.h"
#include "StockMessages.h"
#include "utils/Error.h"

namespace core::algo {
    class Wallet final {
    public:
        Wallet(const std::initializer_list<std::pair<const Currency, Balance>>& bals) noexcept:
            m_balances(bals) {}

        void update_balance(const Currency currency, const Balance& amount) noexcept {
            m_balances[currency] = amount;
        }

        [[nodiscard]]
        Balance balance(const Currency currency) const noexcept {
            return m_balances.at(currency);
        }

        friend std::ostream &operator<<(std::ostream &os, const Wallet &wallet);

    private:
        std::unordered_map<Currency, Balance> m_balances;
    };
}
