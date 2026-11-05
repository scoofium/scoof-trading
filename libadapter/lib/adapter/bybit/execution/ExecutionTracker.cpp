#include "adapter/bybit/execution/ExecutionTracker.h"

#include "adapter/bybit/details/ExecutionConverter.h"
#include "adapter/bybit/instrument/Symbology.h"
#include "adapter/common/details/AccountBalances.h"
#include "adapter/common/details/Decimals.h"

namespace scoof::adapter::bybit {
    namespace {
        // The statuses after which nothing more happens to a Bybit order but fills arriving late.
        bool closes(const api::OrderStatus status) noexcept {
            return status == api::OrderStatus::Cancelled || status == api::OrderStatus::PartiallyFilledCanceled || status == api::OrderStatus::Deactivated;
        }

        // A stop order Bybit no longer holds back: triggered, or trading since.
        bool past_trigger(const api::OrderStatus status) noexcept {
            return status == api::OrderStatus::Triggered || status == api::OrderStatus::New || status == api::OrderStatus::PartiallyFilled
                || status == api::OrderStatus::Filled;
        }
    }

    ExecutionTracker::ExecutionTracker(const Instruments& instruments, const Currencies& currencies):
        ExecutionTrackerBase(instruments),
        _currencies(currencies) {}

    std::optional<ClientOrderId> ExecutionTracker::client_order_id(const api::Order& order) {
        return details::client_order_id(order);
    }

    std::vector<OrderEvent> ExecutionTracker::on_order(const api::Order& update, const std::chrono::milliseconds ts_local) {
        ++_stats.orders;
        std::vector<OrderEvent> applied;
        const Instrument* found = instrument(instrument_id(update.category, update.symbol));
        const auto id = details::client_order_id(update);
        const auto venue_id = VenueOrderId::from(update.order_id);
        if (found == nullptr || !id || !venue_id) {
            ++_stats.skipped;
            return applied;
        }
        const InstrumentSpec& spec = spec_of(*found);
        Tracked* tracked = find_or_adopt(*id, spec, details::to_order_params(spec, update), update.created_time);
        if (tracked == nullptr) {
            return applied;
        }
        const Order& order = tracked->order;
        const auto ts = update.updated_time;

        // Bybit has it, so it was sent.
        if (order.status() == OrderStatus::Initialized) {
            apply(*tracked, OrderSubmitted{.client_order_id = *id, .ts_venue = ts, .ts_local = ts_local}, applied);
        }
        if (update.status == api::OrderStatus::Rejected) {
            apply(*tracked, OrderRejected{.client_order_id = *id, .reason = update.reject_reason, .ts_venue = ts, .ts_local = ts_local}, applied);
            return applied;
        }
        if (!order.venue_order_id()) {
            apply(*tracked, OrderAccepted{.client_order_id = *id, .venue_order_id = *venue_id, .ts_venue = ts, .ts_local = ts_local}, applied);
            apply_waiting(*tracked, applied);
        }

        // Amended. Bybit sizes a spot market buy in the quote coin, so its size says nothing here.
        const auto size = details::sized_in_quote(update) ? std::nullopt : adapter::details::quantity(spec, update.qty);
        const auto price = update.price ? adapter::details::price(spec, *update.price) : std::nullopt;
        const auto trigger_price = adapter::details::exact_price(update.trigger_price);
        const auto trigger = trigger_price ? spec.make_price(*trigger_price) : std::nullopt;
        amend(*tracked, size, price, trigger, ts, ts_local, applied);

        if (has_trigger(order.type()) && order.status() == OrderStatus::Accepted && past_trigger(update.status)) {
            apply(*tracked, OrderTriggered{.client_order_id = *id, .ts_venue = ts, .ts_local = ts_local}, applied);
        }
        if (closes(update.status)) {
            // Fills Bybit counts that have not come yet: the close waits for them.
            const auto executed = update.cum_exec_qty ? adapter::details::quantity(spec, *update.cum_exec_qty) : std::nullopt;
            close(*tracked, OrderCanceled{.client_order_id = *id, .ts_venue = ts, .ts_local = ts_local}, executed, applied);
        }
        return applied;
    }

    std::vector<OrderEvent> ExecutionTracker::on_execution(const api::Execution& execution, const std::chrono::milliseconds ts_local) {
        ++_stats.executions;
        std::vector<OrderEvent> applied;
        const Instrument* found = instrument(instrument_id(execution.category, execution.symbol));
        if (found == nullptr) {
            ++_stats.skipped;
            return applied;
        }
        auto fill = details::to_fill(*found, execution, ts_local);
        if (!fill) {
            ++(fill.error() == details::ExecutionSkip::not_a_trade ? _stats.not_trades : _stats.skipped);
            return applied;
        }

        Tracked* tracked = find(fill->client_order_id);
        // Ours, filled before its first update came: Bybit has it, so it was sent.
        if (tracked != nullptr && tracked->order.status() == OrderStatus::Initialized) {
            apply(*tracked, OrderSubmitted{.client_order_id = fill->client_order_id, .ts_venue = fill->ts_venue, .ts_local = ts_local}, applied);
        }
        if (const auto result = this->fill(tracked, spec_of(*found), *fill); !result && result.error() == OrderError::DuplicateFill) {
            return applied;
        }
        if (tracked == nullptr) {
            _waiting.push_back(*fill);
            if (_waiting.size() > MAX_WAITING_FILLS) {
                _waiting.pop_front();
            }
        }
        applied.push_back(*fill);
        if (tracked != nullptr) {
            apply_held(*tracked, applied);
        }
        return applied;
    }

    bool ExecutionTracker::is_funding(const api::Execution& execution) noexcept {
        return details::is_funding(execution);
    }

    std::optional<FundingPayment> ExecutionTracker::on_funding(const api::Execution& execution, const std::chrono::milliseconds ts_local) {
        ++_stats.executions;
        const Instrument* found = instrument(instrument_id(execution.category, execution.symbol));
        if (found == nullptr) {
            ++_stats.skipped;
            return std::nullopt;
        }
        auto payment = details::to_funding_payment(*found, execution, ts_local);
        if (!payment) {
            ++_stats.skipped;
            return std::nullopt;
        }
        if (!apply_funding(*payment)) {
            return std::nullopt;
        }
        return *payment;
    }

    void ExecutionTracker::apply_waiting(Tracked& tracked, std::vector<OrderEvent>& applied) {
        const ClientOrderId& id = tracked.order.client_order_id();
        for (auto it = _waiting.begin(); it != _waiting.end();) {
            if (it->client_order_id == id) {
                // Its position has it already; only the order is behind.
                apply(tracked, *it, applied);
                it = _waiting.erase(it);
            } else {
                ++it;
            }
        }
        apply_held(tracked, applied);
    }

    std::optional<PositionSnapshot> ExecutionTracker::on_position(const api::Position& update, const std::chrono::milliseconds ts_local) {
        return position_update(instrument(instrument_id(update.category, update.symbol)),
                               [&](const InstrumentSpec& spec) { return details::to_position_snapshot(spec, update, ts_local); });
    }

    std::vector<AccountBalance> ExecutionTracker::on_wallet(const api::Wallet& wallet) const {
        std::vector<AccountBalance> out;
        for (const api::CoinBalance& coin: wallet.coins) {
            if (const auto balance = adapter::details::to_balance(_currencies, coin.coin, coin.wallet_balance, coin.locked)) {
                out.push_back(*balance);
            }
        }
        return out;
    }
}
