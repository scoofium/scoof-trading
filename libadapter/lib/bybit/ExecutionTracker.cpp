#include "ExecutionTracker.h"

#include <utility>

#include "bybit/Symbology.h"
#include "bybit/details/ExecutionConverter.h"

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

    ExecutionTracker::ExecutionTracker(const Instruments& instruments):
        _instruments(instruments) {}

    const Instrument* ExecutionTracker::instrument(const api::Category category, const std::string_view symbol) const {
        const auto id = instrument_id(category, symbol);
        return id ? _instruments.find(*id) : nullptr;
    }

    bool ExecutionTracker::track(Order order) {
        const ClientOrderId id = order.client_order_id();
        return _orders.try_emplace(id, Tracked{.order = std::move(order)}).second;
    }

    std::expected<void, OrderError> ExecutionTracker::apply(const OrderEvent& event) {
        const ClientOrderId& id = std::visit([](const auto& concrete) -> const ClientOrderId& { return concrete.client_order_id; }, event);
        const auto it = _orders.find(id);
        if (it == _orders.end()) {
            return std::unexpected(OrderError::WrongOrder);
        }
        return it->second.order.apply(event);
    }

    void ExecutionTracker::apply(Tracked& tracked, const OrderEvent& event, std::vector<OrderEvent>& applied) {
        if (tracked.order.apply(event)) {
            applied.push_back(event);
        } else {
            ++_stats.refused;
        }
    }

    std::vector<OrderEvent> ExecutionTracker::on_order(const api::Order& update, const std::chrono::milliseconds ts_init) {
        ++_stats.orders;
        std::vector<OrderEvent> applied;
        const Instrument* found = instrument(update.category, update.symbol);
        const auto id = details::client_order_id(update);
        const auto venue_id = VenueOrderId::from(update.order_id);
        if (found == nullptr || !id || !venue_id) {
            ++_stats.skipped;
            return applied;
        }
        const InstrumentSpec& spec = spec_of(*found);
        const auto ts = update.updated_time;

        auto it = _orders.find(*id);
        if (it == _orders.end()) {
            // Placed elsewhere: tracked from here, as made when Bybit says it was.
            auto params = details::to_order_params(spec, update);
            auto made = params ? Order::from(spec, *params, update.created_time) : std::nullopt;
            if (!made) {
                ++_stats.skipped;
                return applied;
            }
            it = _orders.emplace(*id, Tracked{.order = std::move(*made)}).first;
        }
        Tracked& tracked = it->second;
        const Order& order = tracked.order;

        // Bybit has it, so it was sent.
        if (order.status() == OrderStatus::Initialized) {
            apply(tracked, OrderSubmitted{.client_order_id = *id, .ts_event = ts, .ts_init = ts_init}, applied);
        }
        if (update.status == api::OrderStatus::Rejected) {
            apply(tracked, OrderRejected{.client_order_id = *id, .reason = update.reject_reason, .ts_event = ts, .ts_init = ts_init}, applied);
            return applied;
        }
        if (!order.venue_order_id()) {
            apply(tracked, OrderAccepted{.client_order_id = *id, .venue_order_id = *venue_id, .ts_event = ts, .ts_init = ts_init}, applied);
            apply_waiting(tracked, applied);
        }

        if (order.is_open()) {
            // Amended. Bybit sizes a spot market buy in the quote coin, so its size says nothing here.
            const auto size = details::sized_in_quote(update) ? std::nullopt : spec.make_quantity(Quantity<>(static_cast<FixedValue>(update.qty.raw()), update.qty.precision()));
            const auto price = has_price(order.type()) && update.price ? spec.make_price(Price<>(update.price->raw(), update.price->precision())) : std::nullopt;
            const auto trigger = has_trigger(order.type()) && update.trigger_price && update.trigger_price->raw() != 0
                                     ? spec.make_price(Price<>(update.trigger_price->raw(), update.trigger_price->precision()))
                                     : std::nullopt;
            const bool resized = size && *size != order.quantity() && size->raw() > order.filled_quantity().raw();
            const bool repriced = price && price != order.price();
            const bool retriggered = trigger && trigger != order.trigger_price();
            if (resized || repriced || retriggered) {
                apply(tracked,
                      OrderUpdated{.client_order_id = *id, .quantity = resized ? *size : order.quantity(), .price = repriced ? price : std::nullopt,
                                   .trigger_price = retriggered ? trigger : std::nullopt, .ts_event = ts, .ts_init = ts_init},
                      applied);
            }
        }
        if (has_trigger(order.type()) && order.status() == OrderStatus::Accepted && past_trigger(update.status)) {
            apply(tracked, OrderTriggered{.client_order_id = *id, .ts_event = ts, .ts_init = ts_init}, applied);
        }
        if (closes(update.status) && order.is_open()) {
            // Fills Bybit counts that have not come yet: the close waits for them.
            const auto executed = update.cum_exec_qty ? spec.make_quantity(Quantity<>(static_cast<FixedValue>(update.cum_exec_qty->raw()), update.cum_exec_qty->precision()))
                                                      : std::nullopt;
            const OrderEvent close = OrderCanceled{.client_order_id = *id, .ts_event = ts, .ts_init = ts_init};
            if (executed && executed->raw() > order.filled_quantity().raw()) {
                tracked.held_close = close;
                tracked.held_until = executed->raw();
            } else {
                apply(tracked, close, applied);
            }
        }
        return applied;
    }

    std::vector<OrderEvent> ExecutionTracker::on_execution(const api::Execution& execution, const std::chrono::milliseconds ts_init) {
        ++_stats.executions;
        std::vector<OrderEvent> applied;
        const Instrument* found = instrument(execution.category, execution.symbol);
        if (found == nullptr) {
            ++_stats.skipped;
            return applied;
        }
        auto fill = details::to_fill(*found, execution, ts_init);
        if (!fill) {
            ++(fill.error() == details::ExecutionSkip::not_a_trade ? _stats.not_trades : _stats.skipped);
            return applied;
        }

        const auto it = _orders.find(fill->client_order_id);
        if (it != _orders.end()) {
            // Ours, filled before its first update came: Bybit has it, so it was sent.
            if (it->second.order.status() == OrderStatus::Initialized) {
                apply(it->second, OrderSubmitted{.client_order_id = fill->client_order_id, .ts_event = fill->ts_event, .ts_init = ts_init}, applied);
            }
            // The order tells a repeat apart; the position would count it twice.
            if (const auto result = it->second.order.apply(*fill); !result) {
                ++_stats.refused;
                if (result.error() == OrderError::DuplicateFill) {
                    return applied;
                }
            }
        } else {
            _waiting.push_back(*fill);
            if (_waiting.size() > MAX_WAITING_FILLS) {
                _waiting.pop_front();
            }
        }
        if (!position_of(spec_of(*found)).apply(*fill)) {
            ++_stats.refused;
        }
        applied.push_back(*fill);
        if (it != _orders.end()) {
            apply_held(it->second, applied);
        }
        return applied;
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

    void ExecutionTracker::apply_held(Tracked& tracked, std::vector<OrderEvent>& applied) {
        if (tracked.held_close && tracked.order.filled_quantity().raw() >= tracked.held_until) {
            const OrderEvent close = std::move(*tracked.held_close);
            tracked.held_close.reset();
            apply(tracked, close, applied);
        }
    }

    std::optional<PositionSnapshot> ExecutionTracker::on_position(const api::Position& update, const std::chrono::milliseconds ts_init) {
        ++_stats.positions;
        const Instrument* found = instrument(update.category, update.symbol);
        if (found == nullptr) {
            ++_stats.skipped;
            return std::nullopt;
        }
        auto snapshot = details::to_position_snapshot(spec_of(*found), update, ts_init);
        if (!snapshot) {
            ++_stats.skipped;
            return std::nullopt;
        }
        const auto kept = _positions.find(snapshot->instrument_id);
        if (kept == _positions.end()) {
            if (!reset_position(*snapshot)) {
                ++_stats.skipped;
            }
        } else if (!kept->second.matches(*snapshot)) {
            ++_stats.position_mismatches;
        }
        return *snapshot;
    }

    bool ExecutionTracker::reset_position(const PositionSnapshot& snapshot) {
        const Instrument* found = _instruments.find(snapshot.instrument_id);
        auto position = found ? Position::from(spec_of(*found), snapshot) : std::nullopt;
        if (!position) {
            return false;
        }
        _positions.insert_or_assign(snapshot.instrument_id, std::move(*position));
        return true;
    }

    Position& ExecutionTracker::position_of(const InstrumentSpec& spec) {
        return _positions.try_emplace(spec.id(), spec).first->second;
    }

    const Order* ExecutionTracker::order(const ClientOrderId& id) const noexcept {
        const auto it = _orders.find(id);
        return it != _orders.end() ? &it->second.order : nullptr;
    }

    const Position* ExecutionTracker::position(const InstrumentId& id) const noexcept {
        const auto it = _positions.find(id);
        return it != _positions.end() ? &it->second : nullptr;
    }

    std::size_t ExecutionTracker::forget_closed() {
        return std::erase_if(_orders, [](const auto& entry) { return entry.second.order.is_closed() && !entry.second.held_close; });
    }
}
