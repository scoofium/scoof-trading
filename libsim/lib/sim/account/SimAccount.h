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
#include "model/instrument/Instrument.h"
#include "model/order/event/OrderFilled.h"
#include "model/position/Position.h"
#include "sim/account/BalanceChange.h"

namespace scoof::sim {
    // The account a simulated venue keeps: balances per currency, at their currencies'
    // precisions, and positions, net per instrument. A fill of a contract has its realized
    // profit go to the currency it settles in; a fill of a pair is cash, as on a spot account:
    // what changed hands moves the balances of both its currencies, neither of which may go
    // below zero. A commission comes out of the currency it was charged in. Funding goes to,
    // or comes out of, the currency it is paid in, and is kept apart too. Margin is not kept:
    // the balances of contracts' currencies may go below zero. Of one thread, its venue's.
    class SimAccount final {
    public:
        // Adds `amount` to the balance of `currency`, at its precision; false if it does not fit.
        [[nodiscard]]
        bool deposit(const Currency& currency, Money amount, std::chrono::milliseconds ts = {});

        // Applies `fill` to its position in `instrument`, made if new, and what it moved to the
        // balances, its commission among them, `settlement` being the currency the instrument
        // settles in; false, changing nothing, if the position refuses it, the balances cannot
        // hold it, or it is of a pair whose balances it would take below zero.
        [[nodiscard]]
        bool apply(const Instrument& instrument, const Currency& settlement, const OrderFilled& fill);

        // Applies `payment` to the position of its instrument and to the balance of its currency;
        // false, changing nothing, for an instrument no fill moved, or if it does not fit.
        [[nodiscard]]
        bool apply(const FundingPayment& payment);

        // Nothing for a currency never held.
        [[nodiscard]]
        std::optional<Money> balance(std::string_view currency) const;

        // The currency of `symbol`, as held; null for one never held.
        [[nodiscard]]
        const Currency* currency(std::string_view symbol) const;

        // Every currency held, with its balance.
        [[nodiscard]]
        const std::map<std::string, Money, std::less<>>& balances() const noexcept {
            return _balances;
        }

        // The funding received, net, per currency: below zero when more was paid. A currency
        // is here once a payment in it is.
        [[nodiscard]]
        const std::map<std::string, Money, std::less<>>& funding() const noexcept {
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
        using Marks = std::function<std::optional<Price>(const Position& position)>;

        // The balance of `currency` and what the open positions settled in it would make closed
        // at `marks`: what the account is worth in it. A pair's position, paid for in cash, is
        // worth its quantity at the mark in its quote currency, and is no part of its base
        // currency's worth, which is what the balance holds besides. Nothing for a currency
        // never held, or if a position open has no mark.
        [[nodiscard]]
        std::optional<Money> equity(std::string_view currency, const Marks& marks) const;

        // The largest fall of the balance of `currency` from a high it had before, the pairs'
        // positions in it at cost, as BalanceChange::at_cost has it: buying is no fall; nothing
        // for a currency never held.
        [[nodiscard]]
        std::optional<Money> max_drawdown(std::string_view currency) const;

        // Forgets everything.
        void clear();

    private:
        // Adds `amount` to the balance of `currency`, and writes the change down; false if it
        // does not fit.
        [[nodiscard]]
        bool add(const Currency& currency, Money amount, std::chrono::milliseconds ts);

        // The balance `balance` of `currency`, the pairs' positions at cost: see BalanceChange.
        [[nodiscard]]
        Money at_cost(const Currency& currency, Money balance) const;

        std::map<std::string, Money, std::less<>> _balances;
        std::map<std::string, Money, std::less<>> _funding;
        std::unordered_map<InstrumentId, Position> _positions;
        std::unordered_map<InstrumentId, std::string> _settled_in; // the currency each position's profit goes to
        std::unordered_map<InstrumentId, std::string> _base_of;    // of each pair's position, its base currency
        std::map<std::string, Currency, std::less<>> _currencies;  // each held
        std::vector<BalanceChange> _history;
    };
}
