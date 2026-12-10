#include "sim/account/SimAccount.h"

#include <algorithm>
#include <cassert>
#include <utility>
#include <variant>
#include <vector>

#include "model/instrument/CurrencyPair.h"
#include "model/order/OrderSide.h"
#include "model/position/PositionSide.h"

namespace scoof::sim {
    namespace {
        // `balance` plus `amount`, at the precision of `balance`; nothing if it does not fit.
        [[nodiscard]]
        std::optional<Money> plus(const Money balance, const Money amount) {
            const auto scaled = rescale(amount, balance.precision());
            return scaled ? checked_add(balance, *scaled) : std::nullopt;
        }

        // `amount` with the sign of `position`'s side: below zero for a short.
        [[nodiscard]]
        std::optional<Money> signed_by(const Position& position, const Money amount) {
            return position.side() == PositionSide::Short ? checked_sub(Money(0, amount.precision()), amount) : std::optional(amount);
        }

        // What changes of each currency's balance, in the order first changed.
        struct Change final {
            const Currency* currency;
            Money amount;
        };

        // Adds `amount` of `currency` to `changes`; false if it does not fit.
        bool change(std::vector<Change>& changes, const Currency& currency, const Money amount) {
            const auto it = std::ranges::find(changes, currency.symbol(), [](const Change& kept) { return kept.currency->symbol(); });
            if (it == changes.end()) {
                changes.push_back(Change{.currency = &currency, .amount = amount});
                return true;
            }
            const auto sum = checked_add(it->amount, amount);
            if (!sum) {
                return false;
            }
            it->amount = *sum;
            return true;
        }
    }

    bool SimAccount::deposit(const Currency& currency, const Money amount, const std::chrono::milliseconds ts) {
        return add(currency, amount, ts);
    }

    bool SimAccount::apply(const Instrument& instrument, const Currency& settlement, const OrderFilled& fill) {
        const auto kept = _positions.find(fill.instrument_id);
        Position position = kept == _positions.end() ? Position::of(instrument) : kept->second;
        const Money realized_before = position.realized_pnl();
        if (!position.apply(fill)) {
            return false;
        }

        // What each balance changes by, all worked out before any changes: of a pair, what
        // changed hands, of a contract, the profit; and the commission.
        std::vector<Change> changes;
        const auto* pair = std::get_if<CurrencyPair>(&instrument);
        if (pair != nullptr) {
            const auto quote = notional_at(fill.last_price, fill.last_quantity, pair->quote_currency().precision());
            const auto bought = as_money(fill.last_quantity);
            const auto base = bought ? rescale(*bought, pair->base_currency().precision()) : std::nullopt;
            if (!quote || !base) {
                return false;
            }
            const bool buy = fill.side == OrderSide::Buy;
            if (!change(changes, pair->base_currency(), buy ? *base : -*base) || !change(changes, pair->quote_currency(), buy ? -*quote : *quote)) {
                return false;
            }
        } else {
            const auto profit = checked_sub(position.realized_pnl(), realized_before);
            if (!profit || (profit->raw() != 0 && !change(changes, settlement, *profit))) {
                return false;
            }
        }
        if (fill.commission.raw() != 0 && !change(changes, fill.commission_currency, -fill.commission)) {
            return false;
        }
        for (const Change& changed: changes) {
            const auto after = plus(balance(changed.currency->symbol()).value_or(Money(0, changed.currency->precision())), changed.amount);
            if (!after || (pair != nullptr && after->raw() < 0)) {
                return false; // a cash account pays with what it has
            }
        }

        _positions.insert_or_assign(fill.instrument_id, std::move(position));
        _settled_in.insert_or_assign(fill.instrument_id, std::string(settlement.symbol()));
        if (pair != nullptr) {
            _base_of.insert_or_assign(fill.instrument_id, std::string(pair->base_currency().symbol()));
        }
        for (const Change& changed: changes) {
            if (changed.amount.raw() != 0) {
                [[maybe_unused]] const bool added = add(*changed.currency, changed.amount, fill.ts_venue.since_epoch());
                assert(added && "a change worked out to fit did not");
            }
        }
        return true;
    }

    bool SimAccount::apply(const FundingPayment& payment) {
        const auto kept = _positions.find(payment.instrument_id);
        if (kept == _positions.end()) {
            return false;
        }
        // The position, the balance and the total, all worked out before any changes.
        Position position = kept->second;
        const auto it = _funding.find(payment.currency.symbol());
        const auto total = it == _funding.end() ? std::optional(payment.amount) : checked_add(it->second, payment.amount);
        const auto settled = plus(balance(payment.currency.symbol()).value_or(Money(0, payment.currency.precision())), payment.amount);
        if (!position.apply(payment) || !total || !settled) {
            return false;
        }

        kept->second = std::move(position);
        _funding.insert_or_assign(std::string(payment.currency.symbol()), *total);
        if (payment.amount.raw() != 0) {
            [[maybe_unused]] const bool added = add(payment.currency, payment.amount, payment.ts_venue.since_epoch());
            assert(added && "a payment worked out to fit did not");
        }
        return true;
    }

    std::optional<Money> SimAccount::balance(const std::string_view currency) const {
        const auto it = _balances.find(currency);
        return it == _balances.end() ? std::nullopt : std::optional(it->second);
    }

    const Currency* SimAccount::currency(const std::string_view symbol) const {
        const auto it = _currencies.find(symbol);
        return it == _currencies.end() ? nullptr : &it->second;
    }

    const Position* SimAccount::position(const InstrumentId& instrument) const {
        const auto it = _positions.find(instrument);
        return it == _positions.end() ? nullptr : &it->second;
    }

    std::optional<Money> SimAccount::equity(const std::string_view currency, const Marks& marks) const {
        std::optional<Money> worth = balance(currency);
        for (const auto& [instrument, position]: _positions) {
            if (!worth) {
                break;
            }
            if (!position.is_open()) {
                continue;
            }
            const auto base = _base_of.find(instrument);
            const bool is_pair = base != _base_of.end();
            if (is_pair && base->second == currency) {
                // Held in the pair's position, which its quote currency's worth counts.
                const auto amount = as_money(position.quantity());
                const auto held = amount ? signed_by(position, *amount) : std::nullopt;
                worth = held ? plus(*worth, -*held) : std::nullopt;
                continue;
            }
            const auto settled = _settled_in.find(instrument);
            if (settled == _settled_in.end() || settled->second != currency) {
                continue;
            }
            const auto mark = marks(position);
            if (!mark) {
                return std::nullopt;
            }
            // A pair's position is worth what it holds, paid for already; a contract's, what it would make.
            const auto value = is_pair ? checked_mul(*mark, position.quantity()) : position.unrealized_pnl(*mark);
            const auto counted = value && is_pair ? signed_by(position, *value) : value;
            worth = counted ? plus(*worth, *counted) : std::nullopt;
        }
        return worth;
    }

    std::optional<Money> SimAccount::max_drawdown(const std::string_view currency) const {
        std::optional<Money> peak;
        std::optional<Money> drawdown;
        for (const BalanceChange& change: _history) {
            if (change.currency != currency) {
                continue;
            }
            if (!peak || change.at_cost > *peak) {
                peak = change.at_cost;
            }
            const Money fall = *peak - change.at_cost;
            if (!drawdown || fall > *drawdown) {
                drawdown = fall;
            }
        }
        return drawdown;
    }

    void SimAccount::clear() {
        _balances.clear();
        _funding.clear();
        _positions.clear();
        _settled_in.clear();
        _base_of.clear();
        _currencies.clear();
        _history.clear();
    }

    bool SimAccount::add(const Currency& currency, const Money amount, const std::chrono::milliseconds ts) {
        const auto it = _balances.find(currency.symbol());
        const Money before = it == _balances.end() ? Money(0, currency.precision()) : it->second;
        const auto after = plus(before, amount);
        if (!after) {
            return false;
        }
        _balances.insert_or_assign(std::string(currency.symbol()), *after);
        _currencies.try_emplace(std::string(currency.symbol()), currency);
        _history.push_back(BalanceChange{.ts = ts, .currency = std::string(currency.symbol()), .balance = *after, .at_cost = at_cost(currency, *after)});
        return true;
    }

    Money SimAccount::at_cost(const Currency& currency, const Money balance) const {
        Money worth = balance;
        for (const auto& [instrument, base]: _base_of) {
            const Position& position = _positions.at(instrument);
            if (!position.is_open()) {
                continue;
            }
            std::optional<Money> moved;
            if (base == currency.symbol()) {
                const auto amount = as_money(position.quantity());
                const auto held = amount ? signed_by(position, *amount) : std::nullopt;
                moved = held ? std::optional(-*held) : std::nullopt;
            } else if (_settled_in.at(instrument) == currency.symbol()) {
                moved = signed_by(position, position.cost_basis());
            }
            const auto sum = moved ? plus(worth, *moved) : std::nullopt;
            worth = sum.value_or(worth); // too large to count: the balance alone
        }
        return worth;
    }
}
