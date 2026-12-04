#include "adapter/common/execution/ExecutionTrackerBase.h"

#include <utility>
#include <variant>

namespace scoof::adapter {
    ExecutionTrackerBase::ExecutionTrackerBase(const Instruments& instruments):
        _instruments(instruments) {}

    bool ExecutionTrackerBase::track(Order order) {
        const ClientOrderId id = order.client_order_id();
        return _orders.try_emplace(id, Tracked{.order = std::move(order)}).second;
    }

    std::expected<void, OrderError> ExecutionTrackerBase::apply(const OrderEvent& event) {
        Tracked* tracked = find(client_order_id_of(event));
        if (tracked == nullptr) {
            return std::unexpected(OrderError::WrongOrder);
        }
        return tracked->order.apply(event);
    }

    bool ExecutionTrackerBase::reset_position(const PositionSnapshot& snapshot) {
        const Instrument* found = _instruments.find(snapshot.instrument_id);
        auto position = found ? Position::from(*found, snapshot) : std::nullopt;
        if (!position) {
            return false;
        }
        _positions.insert_or_assign(snapshot.instrument_id, std::move(*position));
        return true;
    }

    bool ExecutionTrackerBase::apply_funding(const FundingPayment& payment) {
        const auto kept = _positions.find(payment.instrument_id);
        if (kept == _positions.end() || !kept->second.apply(payment)) {
            ++_stats.skipped;
            return false;
        }
        ++_stats.funding_payments;
        return true;
    }

    const Order* ExecutionTrackerBase::order(const ClientOrderId& id) const noexcept {
        const auto it = _orders.find(id);
        return it != _orders.end() ? &it->second.order : nullptr;
    }

    const Position* ExecutionTrackerBase::position(const InstrumentId& id) const noexcept {
        const auto it = _positions.find(id);
        return it != _positions.end() ? &it->second : nullptr;
    }

    std::vector<const Order*> ExecutionTrackerBase::open_orders() const {
        std::vector<const Order*> out;
        for (const auto& [id, tracked]: _orders) {
            if (tracked.order.is_open()) {
                out.push_back(&tracked.order);
            }
        }
        return out;
    }

    std::size_t ExecutionTrackerBase::forget_closed() {
        return std::erase_if(_orders, [](const auto& entry) { return entry.second.order.is_closed() && !entry.second.held_close; });
    }

    const Instrument* ExecutionTrackerBase::instrument(const std::optional<InstrumentId>& id) const {
        return id ? _instruments.find(*id) : nullptr;
    }

    ExecutionTrackerBase::Tracked* ExecutionTrackerBase::find(const ClientOrderId& id) {
        const auto it = _orders.find(id);
        return it != _orders.end() ? &it->second : nullptr;
    }

    ExecutionTrackerBase::Tracked* ExecutionTrackerBase::find_or_adopt(const ClientOrderId& id, const InstrumentSpec& spec,
                                                                       const std::expected<OrderParams, details::ExecutionSkip>& params,
                                                                       const std::chrono::milliseconds created) {
        if (Tracked* tracked = find(id)) {
            return tracked;
        }
        auto made = params ? Order::from(spec, *params, created) : std::nullopt;
        if (!made) {
            ++_stats.skipped;
            return nullptr;
        }
        return &_orders.emplace(id, Tracked{.order = std::move(*made)}).first->second;
    }

    void ExecutionTrackerBase::apply(Tracked& tracked, const OrderEvent& event, std::vector<OrderEvent>& applied) {
        if (tracked.order.apply(event)) {
            applied.push_back(event);
        } else {
            ++_stats.refused;
        }
    }

    void ExecutionTrackerBase::submitted(Tracked& tracked, const VenueTime ts_venue, const LocalTime ts_local, std::vector<OrderEvent>& applied) {
        if (tracked.order.status() == OrderStatus::Initialized) {
            apply(tracked, OrderSubmitted{.client_order_id = tracked.order.client_order_id(), .ts_venue = ts_venue, .ts_local = ts_local}, applied);
        }
    }

    void ExecutionTrackerBase::acknowledged(Tracked& tracked, const VenueOrderId& venue_id, const VenueTime ts_venue, const LocalTime ts_local,
                                            std::vector<OrderEvent>& applied) {
        submitted(tracked, ts_venue, ts_local, applied);
        if (!tracked.order.venue_order_id()) {
            apply(tracked, OrderAccepted{.client_order_id = tracked.order.client_order_id(), .venue_order_id = venue_id, .ts_venue = ts_venue, .ts_local = ts_local},
                  applied);
        }
    }

    void ExecutionTrackerBase::amend(Tracked& tracked, const std::optional<Quantity>& size, const std::optional<Price>& price,
                                     const std::optional<Price>& trigger, const VenueTime ts_venue, const LocalTime ts_local,
                                     std::vector<OrderEvent>& applied) {
        const Order& order = tracked.order;
        if (!order.is_open()) {
            return;
        }
        const bool resized = size && *size != order.quantity() && size->raw() > order.filled_quantity().raw();
        const bool repriced = has_price(order.type()) && price && price != order.price();
        const bool retriggered = has_trigger(order.type()) && trigger && trigger != order.trigger_price();
        if (resized || repriced || retriggered) {
            apply(tracked,
                  OrderUpdated{.client_order_id = order.client_order_id(), .quantity = resized ? *size : order.quantity(), .price = repriced ? price : std::nullopt,
                               .trigger_price = retriggered ? trigger : std::nullopt, .ts_venue = ts_venue, .ts_local = ts_local},
                  applied);
        }
    }

    void ExecutionTrackerBase::close(Tracked& tracked, const OrderEvent& close, const std::optional<Quantity>& filled, std::vector<OrderEvent>& applied) {
        if (!tracked.order.is_open()) {
            return;
        }
        if (filled && filled->raw() > tracked.order.filled_quantity().raw()) {
            tracked.held_close = close;
            tracked.held_until = filled->raw();
            return;
        }
        apply(tracked, close, applied);
    }

    void ExecutionTrackerBase::apply_held(Tracked& tracked, std::vector<OrderEvent>& applied) {
        if (tracked.held_close && tracked.order.filled_quantity().raw() >= tracked.held_until) {
            const OrderEvent close = std::move(*tracked.held_close);
            tracked.held_close.reset();
            apply(tracked, close, applied);
        }
    }

    std::expected<void, OrderError> ExecutionTrackerBase::fill(Tracked* tracked, const InstrumentSpec& spec, const OrderFilled& fill) {
        std::expected<void, OrderError> result;
        if (tracked != nullptr) {
            result = tracked->order.apply(fill);
            if (!result) {
                ++_stats.refused;
                if (result.error() == OrderError::DuplicateFill) {
                    return result;
                }
            }
        }
        auto kept = _positions.find(spec.id());
        if (kept == _positions.end()) {
            const Instrument* found = _instruments.find(spec.id());
            kept = _positions.emplace(spec.id(), found ? Position::of(*found) : Position(spec)).first;
        }
        if (!kept->second.apply(fill)) {
            ++_stats.refused;
        }
        return result;
    }

    bool ExecutionTrackerBase::record_fill(Tracked* tracked, const InstrumentSpec& spec, const OrderFilled& fill, std::vector<OrderEvent>& applied) {
        if (const auto result = this->fill(tracked, spec, fill); !result && result.error() == OrderError::DuplicateFill) {
            return false;
        }
        applied.push_back(fill);
        return true;
    }

    std::optional<PositionSnapshot> ExecutionTrackerBase::observe(const PositionSnapshot& snapshot) {
        const auto kept = _positions.find(snapshot.instrument_id);
        if (kept == _positions.end()) {
            if (!reset_position(snapshot)) {
                ++_stats.skipped;
            }
        } else if (!kept->second.matches(snapshot)) {
            ++_stats.position_mismatches;
        }
        return snapshot;
    }
}
