#include "sim/account/SimAccount.h"

#include <utility>

namespace scoof::sim {
    namespace {
        // `balance` plus `amount`, at the precision of `balance`; nothing if it does not fit.
        std::optional<Money<>> plus(const Money<> balance, const Money<> amount) {
            const auto scaled = rescale(amount, balance.precision());
            return scaled ? checked_add(balance, *scaled) : std::nullopt;
        }
    }

    bool SimAccount::deposit(const Currency& currency, const Money<> amount, const std::chrono::milliseconds ts) {
        return add(currency, amount, ts);
    }

    bool SimAccount::apply(const InstrumentSpec& spec, const Currency& settlement, const OrderFilled& fill) {
        const auto kept = _positions.find(fill.instrument_id);
        Position position = kept == _positions.end() ? Position(spec) : kept->second;
        const Money<> realized_before = position.realized_pnl();
        if (!position.apply(fill)) {
            return false;
        }
        const auto profit = checked_sub(position.realized_pnl(), realized_before);
        if (!profit) {
            return false;
        }
        // Both balances worked out before either changes.
        const auto settled = plus(balance(settlement.symbol()).value_or(Money<>(0, settlement.precision())), *profit);
        if (!settled || !rescale(fill.commission, fill.commission_currency.precision())) {
            return false;
        }

        _positions.insert_or_assign(fill.instrument_id, std::move(position));
        _settled_in.insert_or_assign(fill.instrument_id, std::string(settlement.symbol()));
        if (profit->raw() != 0) {
            add(settlement, *profit, fill.ts_event);
        }
        if (fill.commission.raw() != 0) {
            add(fill.commission_currency, -fill.commission, fill.ts_event);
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
        const auto total = it == _funding.end() ? std::optional(payment.amount) : checked_add_finer(it->second, payment.amount);
        const auto settled = plus(balance(payment.currency.symbol()).value_or(Money<>(0, payment.currency.precision())), payment.amount);
        if (!position.apply(payment) || !total || !settled) {
            return false;
        }

        kept->second = std::move(position);
        _funding.insert_or_assign(std::string(payment.currency.symbol()), *total);
        if (payment.amount.raw() != 0) {
            add(payment.currency, payment.amount, payment.ts_event);
        }
        return true;
    }

    std::optional<Money<>> SimAccount::balance(const std::string_view currency) const {
        const auto it = _balances.find(currency);
        return it == _balances.end() ? std::nullopt : std::optional(it->second);
    }

    const Position* SimAccount::position(const InstrumentId& instrument) const {
        const auto it = _positions.find(instrument);
        return it == _positions.end() ? nullptr : &it->second;
    }

    std::optional<Money<>> SimAccount::equity(const std::string_view currency, const Marks& marks) const {
        std::optional<Money<>> worth = balance(currency);
        for (const auto& [instrument, position]: _positions) {
            if (!worth) {
                break;
            }
            const auto settled = _settled_in.find(instrument);
            if (!position.is_open() || settled == _settled_in.end() || settled->second != currency) {
                continue;
            }
            const auto mark = marks(position);
            const auto open_profit = mark ? position.unrealized_pnl(*mark) : std::nullopt;
            worth = open_profit ? plus(*worth, *open_profit) : std::nullopt;
        }
        return worth;
    }

    std::optional<Money<>> SimAccount::max_drawdown(const std::string_view currency) const {
        std::optional<Money<>> peak;
        std::optional<Money<>> drawdown;
        for (const BalanceChange& change: _history) {
            if (change.currency != currency) {
                continue;
            }
            if (!peak || change.balance > *peak) {
                peak = change.balance;
            }
            const Money<> fall = *peak - change.balance;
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
        _history.clear();
    }

    bool SimAccount::add(const Currency& currency, const Money<> amount, const std::chrono::milliseconds ts) {
        const auto it = _balances.find(currency.symbol());
        const Money<> before = it == _balances.end() ? Money<>(0, currency.precision()) : it->second;
        const auto after = plus(before, amount);
        if (!after) {
            return false;
        }
        _balances.insert_or_assign(std::string(currency.symbol()), *after);
        _history.push_back(BalanceChange{.ts = ts, .currency = std::string(currency.symbol()), .balance = *after});
        return true;
    }
}
