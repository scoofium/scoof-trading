#include "adapter/binance/execution/ExecutionTracker.h"

#include "adapter/binance/details/ExecutionConverter.h"
#include "adapter/binance/instrument/Symbology.h"
#include "adapter/common/details/AccountBalances.h"
#include "adapter/common/details/Decimals.h"

namespace scoof::adapter::binance {
    namespace api = scoof::binance;

    ExecutionTracker::ExecutionTracker(const Instruments& instruments, const Currencies& currencies):
        ExecutionTrackerBase(instruments),
        _currencies(currencies) {}

    template<typename Params>
    ExecutionTrackerBase::Tracked* ExecutionTracker::known(const ClientOrderId& id, const VenueOrderId& venue_id, const InstrumentSpec& spec, const Params& params,
                                                          const std::chrono::milliseconds ts, const LocalTime ts_local, std::vector<OrderEvent>& applied) {
        Tracked* tracked = find_or_adopt(id, spec, params, ts);
        if (tracked == nullptr) {
            return nullptr;
        }
        // Binance has it, so it was sent, and accepted: the stream sends no rejections.
        if (tracked->order.status() == OrderStatus::Initialized) {
            apply(*tracked, OrderSubmitted{.client_order_id = id, .ts_venue = ts, .ts_local = ts_local}, applied);
        }
        if (!tracked->order.venue_order_id()) {
            apply(*tracked, OrderAccepted{.client_order_id = id, .venue_order_id = venue_id, .ts_venue = ts, .ts_local = ts_local}, applied);
        }
        return tracked;
    }

    void ExecutionTracker::triggered(Tracked& tracked, const VenueTime ts_venue, const LocalTime ts_local, std::vector<OrderEvent>& applied) {
        const Order& order = tracked.order;
        if (has_trigger(order.type()) && order.status() == OrderStatus::Accepted) {
            apply(tracked, OrderTriggered{.client_order_id = order.client_order_id(), .ts_venue = ts_venue, .ts_local = ts_local}, applied);
        }
    }

    std::vector<OrderEvent> ExecutionTracker::on_order(const api::OrderUpdate& update, const LocalTime ts_local) {
        ++_stats.orders;
        std::vector<OrderEvent> applied;
        const Instrument* found = instrument(instrument_id(update.symbol));
        const auto id = details::client_order_id(update);
        const auto venue_id = details::venue_order_id(update.order_id);
        if (found == nullptr || !id || !venue_id) {
            ++_stats.skipped;
            return applied;
        }
        const InstrumentSpec& spec = spec_of(*found);
        const auto ts = update.transaction_time;
        Tracked* tracked = known(*id, *venue_id, spec, details::to_order_params(spec, update), ts, ts_local, applied);
        if (tracked == nullptr) {
            return applied;
        }

        if (update.execution_type == api::ExecutionType::Amendment) {
            const auto price = update.price.raw() != 0 ? adapter::details::price(spec, update.price) : std::nullopt;
            amend(*tracked, adapter::details::quantity(spec, update.quantity), price, std::nullopt, ts, ts_local, applied);
        }
        // A stop that triggered goes on as the order it became, a market or a limit one, which
        // its type now says; its first fill says so too.
        const bool became = update.original_type && *update.original_type != update.order_type;
        if (became || update.execution_type == api::ExecutionType::Trade) {
            triggered(*tracked, ts, ts_local, applied);
        }

        if (auto fill = details::to_fill(*found, _currencies, update, ts_local)) {
            ++_stats.executions;
            const auto result = this->fill(tracked, spec, *fill);
            if (!result && result.error() == OrderError::DuplicateFill) {
                return applied;
            }
            if (result) {
                applied.push_back(*fill);
            }
        } else if (fill.error() != details::ExecutionSkip::no_fill) {
            ++_stats.skipped;
        }

        if (update.execution_type == api::ExecutionType::Canceled) {
            close(*tracked, OrderCanceled{.client_order_id = *id, .ts_venue = ts, .ts_local = ts_local}, std::nullopt, applied);
        } else if (update.execution_type == api::ExecutionType::Expired) {
            // What of it an immediate order could not fill, a post-only order that would have
            // taken, or one that would have traded with the account's own.
            close(*tracked, OrderExpired{.client_order_id = *id, .ts_venue = ts, .ts_local = ts_local}, std::nullopt, applied);
        }
        return applied;
    }

    std::vector<OrderEvent> ExecutionTracker::on_order(const api::Order& update, const LocalTime ts_local) {
        ++_stats.orders;
        std::vector<OrderEvent> applied;
        const Instrument* found = instrument(instrument_id(update.symbol));
        const auto id = details::client_order_id(update);
        const auto venue_id = details::venue_order_id(update.order_id);
        if (found == nullptr || !id || !venue_id) {
            ++_stats.skipped;
            return applied;
        }
        const InstrumentSpec& spec = spec_of(*found);
        const auto ts = update.update_time.count() != 0 ? update.update_time : update.time.value_or(std::chrono::milliseconds{});
        Tracked* tracked = known(*id, *venue_id, spec, details::to_order_params(spec, update), update.time.value_or(ts), ts_local, applied);
        if (tracked == nullptr) {
            return applied;
        }

        const auto price = update.price.raw() != 0 ? adapter::details::price(spec, update.price) : std::nullopt;
        amend(*tracked, adapter::details::quantity(spec, update.quantity), price, std::nullopt, ts, ts_local, applied);

        // Its fills, which came before, close it once filled; one ended otherwise is closed once
        // it has filled what Binance says it did.
        const auto executed = adapter::details::quantity(spec, update.executed_quantity);
        if (update.status == api::OrderStatus::Canceled) {
            close(*tracked, OrderCanceled{.client_order_id = *id, .ts_venue = ts, .ts_local = ts_local}, executed, applied);
        } else if (update.status == api::OrderStatus::Expired || update.status == api::OrderStatus::ExpiredInMatch) {
            close(*tracked, OrderExpired{.client_order_id = *id, .ts_venue = ts, .ts_local = ts_local}, executed, applied);
        }
        return applied;
    }

    std::vector<OrderEvent> ExecutionTracker::on_trade(const api::AccountTrade& trade, const ClientOrderId& id, const LocalTime ts_local) {
        ++_stats.executions;
        std::vector<OrderEvent> applied;
        const Instrument* found = instrument(instrument_id(trade.symbol));
        const auto venue_id = details::venue_order_id(trade.order_id);
        auto fill = found ? details::to_fill(*found, _currencies, trade, id, ts_local) : std::unexpected(details::ExecutionSkip::invalid);
        if (found == nullptr || !venue_id || !fill) {
            ++_stats.skipped;
            return applied;
        }
        Tracked* tracked = find(id);
        if (tracked != nullptr) {
            // Binance has it, so it was sent and accepted; and a stop that filled triggered.
            if (tracked->order.status() == OrderStatus::Initialized) {
                apply(*tracked, OrderSubmitted{.client_order_id = id, .ts_venue = trade.time, .ts_local = ts_local}, applied);
            }
            if (!tracked->order.venue_order_id()) {
                apply(*tracked, OrderAccepted{.client_order_id = id, .venue_order_id = *venue_id, .ts_venue = trade.time, .ts_local = ts_local}, applied);
            }
            triggered(*tracked, trade.time, ts_local, applied);
        }
        const auto result = this->fill(tracked, spec_of(*found), *fill);
        if (result) {
            applied.push_back(*fill);
        }
        if (tracked != nullptr) {
            apply_held(*tracked, applied);
        }
        return applied;
    }

    std::optional<ClientOrderId> ExecutionTracker::client_order_id(const api::Order& order) {
        return details::client_order_id(order);
    }

    std::optional<PositionSnapshot> ExecutionTracker::on_position(const api::PositionChange& update, const VenueTime ts_venue, const LocalTime ts_local) {
        return position_update(instrument(instrument_id(update.symbol)),
                               [&](const Instrument& of) { return details::to_position_snapshot(spec_of(of), update, ts_venue, ts_local); });
    }

    std::optional<PositionSnapshot> ExecutionTracker::on_position(const api::PositionRisk& update, const LocalTime ts_local) {
        return position_update(instrument(instrument_id(update.symbol)),
                               [&](const Instrument& of) { return details::to_position_snapshot(spec_of(of), update, ts_local); });
    }

    std::vector<AccountBalance> ExecutionTracker::on_balances(const std::span<const api::BalanceChange> balances) const {
        std::vector<AccountBalance> out;
        for (const api::BalanceChange& balance: balances) {
            if (const auto converted = adapter::details::to_balance(_currencies, balance.asset, balance.wallet_balance, std::nullopt)) {
                out.push_back(*converted);
            }
        }
        return out;
    }

    std::vector<AccountBalance> ExecutionTracker::on_balances(const std::span<const api::AssetBalance> balances) const {
        std::vector<AccountBalance> out;
        for (const api::AssetBalance& balance: balances) {
            if (const auto converted = adapter::details::to_balance(_currencies, balance.asset, balance.balance, std::nullopt)) {
                out.push_back(*converted);
            }
        }
        return out;
    }

    std::optional<FundingPayment> ExecutionTracker::on_funding(const api::Income& income, const LocalTime ts_local) {
        const Instrument* found = income.symbol.empty() ? nullptr : instrument(instrument_id(income.symbol));
        if (found == nullptr) {
            ++_stats.skipped;
            return std::nullopt;
        }
        auto payment = details::to_funding_payment(*found, _currencies, income, ts_local);
        if (!payment) {
            ++_stats.skipped;
            return std::nullopt;
        }
        if (!apply_funding(*payment)) {
            return std::nullopt;
        }
        return *payment;
    }
}
