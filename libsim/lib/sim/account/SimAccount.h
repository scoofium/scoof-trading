#pragma once

#include <chrono>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "model/domain/Currency.h"
#include "model/domain/InstrumentId.h"
#include "model/domain/Money.h"
#include "model/domain/Price.h"
#include "model/funding/FundingPayment.h"
#include "model/instrument/InstrumentSpec.h"
#include "model/order/event/OrderFilled.h"
#include "model/position/Position.h"
#include "sim/account/BalanceChange.h"

namespace scoof::sim {
    // The account a simulated venue keeps: balances per currency, at their currencies'
    // precisions, and positions, net per instrument. A fill's realized profit goes to the
    // currency the instrument settles in, and its commission comes out of the one it was charged
    // in. Funding goes to, or comes out of, the currency it is paid in, and is kept apart too.
    // Margin is not kept: balances may go below zero. Not thread-safe.
    class SimAccount final {
    public:
        // Adds `amount` to the balance of `currency`, at its precision; false if it does not fit.
        bool deposit(const Currency& currency, Money<> amount, std::chrono::milliseconds ts = {});

        // Applies `fill` to its position, made of `spec` if new, and its profit and commission to
        // the balances; false, changing nothing, if the position refuses it.
        bool apply(const InstrumentSpec& spec, const Currency& settlement, const OrderFilled& fill);

        // Applies `payment` to the position of its instrument and to the balance of its currency;
        // false, changing nothing, for an instrument no fill moved, or if it does not fit.
        bool apply(const FundingPayment& payment);

        // Nothing for a currency never held.
        [[nodiscard]]
        std::optional<Money<>> balance(std::string_view currency) const;

        // Every currency held, with its balance.
        [[nodiscard]]
        const std::map<std::string, Money<>, std::less<>>& balances() const noexcept {
            return _balances;
        }

        // The funding received, net, per currency: below zero when more was paid. A currency
        // is here once a payment in it is.
        [[nodiscard]]
        const std::map<std::string, Money<>, std::less<>>& funding() const noexcept {
            return _funding;
        }

        // Null if no fill moved it.
        [[nodiscard]]
        const Position* position(const InstrumentId& instrument) const;

        // Each balance after each change, oldest first.
        [[nodiscard]]
        const std::vector<BalanceChange>& history() const noexcept {
            return _history;
        }

        // What a position is valued at, to tell what closing it would make; nothing if no price
        // is known for it.
        using Marks = std::function<std::optional<Price<>>(const Position& position)>;

        // The balance of `currency` and what the open positions settled in it would make closed
        // at `marks`: what the account is worth in it. Nothing for a currency never held, or
        // if a position open has no mark.
        [[nodiscard]]
        std::optional<Money<>> equity(std::string_view currency, const Marks& marks) const;

        // The largest fall of the balance of `currency` from a high it had before; nothing for a
        // currency never held.
        [[nodiscard]]
        std::optional<Money<>> max_drawdown(std::string_view currency) const;

        // Forgets everything.
        void clear();

    private:
        bool add(const Currency& currency, Money<> amount, std::chrono::milliseconds ts);

        std::map<std::string, Money<>, std::less<>> _balances;
        std::map<std::string, Money<>, std::less<>> _funding;
        std::unordered_map<InstrumentId, Position> _positions;
        std::unordered_map<InstrumentId, std::string> _settled_in; // the currency each position's profit goes to
        std::vector<BalanceChange> _history;
    };
}
