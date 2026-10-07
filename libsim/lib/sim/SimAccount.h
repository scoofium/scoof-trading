#pragma once

#include <chrono>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "domain/Currency.h"
#include "domain/InstrumentId.h"
#include "domain/Money.h"
#include "instrument/InstrumentSpec.h"
#include "order/OrderFilled.h"
#include "position/Position.h"

namespace scoof::sim {
    // A balance as it stood after a change: a deposit, a fill's profit, or its commission.
    struct BalanceChange final {
        std::chrono::milliseconds ts{};
        std::string currency;
        Money<> balance;
    };

    // The account a simulated venue keeps: balances per currency, at their currencies'
    // precisions, and positions, net per instrument. A fill's realized profit goes to the
    // currency the instrument settles in, and its commission comes out of the one it was charged
    // in. Margin is not kept: balances may go below zero. Not thread-safe.
    class SimAccount final {
    public:
        // Adds `amount` to the balance of `currency`, at its precision; false if it does not fit.
        bool deposit(const Currency& currency, Money<> amount, std::chrono::milliseconds ts = {});

        // Applies `fill` to its position, made of `spec` if new, and its profit and commission to
        // the balances; false, changing nothing, if the position refuses it.
        bool apply(const InstrumentSpec& spec, const Currency& settlement, const OrderFilled& fill);

        // Nothing for a currency never held.
        [[nodiscard]]
        std::optional<Money<>> balance(std::string_view currency) const;

        // Every currency held, with its balance.
        [[nodiscard]]
        const std::map<std::string, Money<>, std::less<>>& balances() const noexcept {
            return _balances;
        }

        // Null if no fill moved it.
        [[nodiscard]]
        const Position* position(const InstrumentId& instrument) const;

        // Each balance after each change, oldest first.
        [[nodiscard]]
        const std::vector<BalanceChange>& history() const noexcept {
            return _history;
        }

        // The largest fall of the balance of `currency` from a high it had before; nothing for a
        // currency never held.
        [[nodiscard]]
        std::optional<Money<>> max_drawdown(std::string_view currency) const;

        // Forgets everything.
        void clear();

    private:
        bool add(const Currency& currency, Money<> amount, std::chrono::milliseconds ts);

        std::map<std::string, Money<>, std::less<>> _balances;
        std::unordered_map<InstrumentId, Position> _positions;
        std::vector<BalanceChange> _history;
    };
}
