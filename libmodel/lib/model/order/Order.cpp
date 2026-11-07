#include "model/order/Order.h"

namespace scoof {
    std::optional<Order> Order::from(const InstrumentSpec& spec, const OrderParams& params, const LocalTime ts_local) {
        if (params.quantity.raw() == 0 || params.quantity.precision() != spec.size_precision()) {
            return std::nullopt;
        }
        if (params.price.has_value() != has_price(params.type) || params.trigger_price.has_value() != has_trigger(params.type)) {
            return std::nullopt;
        }
        if ((params.price && params.price->precision() != spec.price_precision())
            || (params.trigger_price && params.trigger_price->precision() != spec.price_precision())) {
            return std::nullopt;
        }
        if (params.post_only && (!has_price(params.type) || params.time_in_force != TimeInForce::GoodTillCancel)) {
            return std::nullopt;
        }
        return Order(spec, params, ts_local);
    }

    std::expected<void, OrderError> Order::apply(const OrderEvent& event) {
        return std::visit([this](const auto& concrete) { return apply(concrete); }, event);
    }

    std::expected<void, OrderError> Order::apply(const OrderSubmitted& event) {
        return transition(event.client_order_id, event.ts_venue, event.ts_local, status() == OrderStatus::Initialized, OrderStatus::Submitted);
    }

    std::expected<void, OrderError> Order::apply(const OrderAccepted& event) {
        if (event.client_order_id != _params.client_order_id) {
            return std::unexpected(OrderError::WrongOrder);
        }
        if (_venue_order_id && *_venue_order_id != event.venue_order_id) {
            return std::unexpected(OrderError::WrongOrder);
        }
        const bool late = _status == OrderStatus::PartiallyFilled || _status == OrderStatus::Filled;
        if (_status != OrderStatus::Submitted && !late) {
            return std::unexpected(OrderError::InvalidTransition);
        }
        _venue_order_id = event.venue_order_id;
        return transition(event.client_order_id, event.ts_venue, event.ts_local, true, late ? _status : OrderStatus::Accepted);
    }

    std::expected<void, OrderError> Order::apply(const OrderRejected& event) {
        const bool allowed = _status == OrderStatus::Initialized || _status == OrderStatus::Submitted;
        auto applied = transition(event.client_order_id, event.ts_venue, event.ts_local, allowed, OrderStatus::Rejected);
        if (applied) {
            _reject_reason = event.reason;
        }
        return applied;
    }

    std::expected<void, OrderError> Order::apply(const OrderTriggered& event) {
        return transition(event.client_order_id, event.ts_venue, event.ts_local, _status == OrderStatus::Accepted && has_trigger(_params.type), OrderStatus::Triggered);
    }

    std::expected<void, OrderError> Order::apply(const OrderUpdated& event) {
        if (event.client_order_id != _params.client_order_id) {
            return std::unexpected(OrderError::WrongOrder);
        }
        if (!scoof::is_open(_status)) {
            return std::unexpected(OrderError::InvalidTransition);
        }
        if (event.quantity.precision() != _size_precision || event.quantity.raw() <= _filled) {
            return std::unexpected(OrderError::InvalidUpdate);
        }
        if ((event.price && (!has_price(_params.type) || event.price->precision() != _price_precision))
            || (event.trigger_price && (!has_trigger(_params.type) || event.trigger_price->precision() != _price_precision))) {
            return std::unexpected(OrderError::InvalidUpdate);
        }
        _params.quantity = event.quantity;
        if (event.price) {
            _params.price = event.price;
        }
        if (event.trigger_price) {
            _params.trigger_price = event.trigger_price;
        }
        return transition(event.client_order_id, event.ts_venue, event.ts_local, true, _status);
    }

    std::expected<void, OrderError> Order::apply(const OrderCanceled& event) {
        return transition(event.client_order_id, event.ts_venue, event.ts_local, scoof::is_open(_status), OrderStatus::Canceled);
    }

    std::expected<void, OrderError> Order::apply(const OrderExpired& event) {
        return transition(event.client_order_id, event.ts_venue, event.ts_local, scoof::is_open(_status), OrderStatus::Expired);
    }

    std::expected<void, OrderError> Order::apply(const OrderFilled& event) {
        if (event.client_order_id != _params.client_order_id || event.instrument_id != _instrument_id || event.side != _params.side
            || (_venue_order_id && *_venue_order_id != event.venue_order_id)) {
            return std::unexpected(OrderError::WrongOrder);
        }
        // A repeat is told apart before the status: a fill applied before the order closed, sent
        // again after, must still say so, as the position took it the first time, and refusing
        // it as any other fill would have it taken again.
        if (std::ranges::contains(_trade_ids, event.trade_id)) {
            return std::unexpected(OrderError::DuplicateFill);
        }
        if (!scoof::is_open(_status)) {
            return std::unexpected(OrderError::InvalidTransition);
        }
        if (event.last_quantity.raw() == 0 || event.last_quantity.precision() != _size_precision || event.last_price.precision() != _price_precision) {
            return std::unexpected(OrderError::InvalidFill);
        }
        if (event.last_quantity.raw() > _params.quantity.raw() - _filled) {
            return std::unexpected(OrderError::Overfill);
        }
        const auto value = checked_mul(event.last_price, event.last_quantity);
        SignedFixedValue notional = 0;
        if (!value || !details::checked_add(_notional, value->raw(), notional)) {
            return std::unexpected(OrderError::Overflow);
        }

        _trade_ids.push_back(event.trade_id);
        _venue_order_id = event.venue_order_id;
        _filled += event.last_quantity.raw();
        _notional = notional;
        _status = _filled == _params.quantity.raw() ? OrderStatus::Filled : OrderStatus::PartiallyFilled;
        _ts_last_venue = event.ts_venue;
        _ts_last_local = event.ts_local;
        ++_events;
        return {};
    }

    std::expected<void, OrderError> Order::transition(const ClientOrderId& id, const std::optional<VenueTime> ts_venue, const LocalTime ts_local, const bool allowed,
                                                      const OrderStatus next) {
        if (id != _params.client_order_id) {
            return std::unexpected(OrderError::WrongOrder);
        }
        if (!allowed) {
            return std::unexpected(OrderError::InvalidTransition);
        }
        _status = next;
        _ts_last_venue = ts_venue;
        _ts_last_local = ts_local;
        ++_events;
        return {};
    }
}
