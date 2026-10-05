#pragma once

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <expected>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

#include "decimal/FixedValue.h"
#include "domain/Identifier.h"
#include "domain/InstrumentId.h"
#include "domain/Money.h"
#include "domain/Price.h"
#include "domain/Quantity.h"
#include "instrument/InstrumentSpec.h"
#include "order/OrderEvents.h"
#include "order/OrderSide.h"
#include "order/OrderStatus.h"
#include "order/OrderType.h"
#include "order/TimeInForce.h"

namespace scoof {
    // Why an Order refused an event; it is left as it was.
    enum class OrderError: std::uint8_t {
        WrongOrder,        // the event is another order's: its client id, or a fill's instrument, side or venue id
        InvalidTransition, // the event cannot happen to an order of its status, or type
        InvalidUpdate,     // a quantity not above what has filled, or a price the order has no use for or at another precision
        InvalidFill,       // a fill of nothing, or at other precisions than the order's
        DuplicateFill,     // a trade already applied
        Overfill,          // more than the order's quantity
        Overflow,          // the value of the fills does not fit
    };

    // What an order is asked to be.
    struct OrderParams final {
        ClientOrderId client_order_id;
        OrderSide side = OrderSide::Buy;
        OrderType type = OrderType::Market;
        Quantity<> quantity;
        std::optional<Price<>> price{};         // limit and stop-limit orders
        std::optional<Price<>> trigger_price{}; // stop orders
        TimeInForce time_in_force = TimeInForce::GoodTillCancel;
        bool post_only = false;   // a limit order rejected rather than taking liquidity
        bool reduce_only = false; // only ever reduces a position
    };

    // An order on an instrument, as of the events applied to it: its terms, its status, and
    // what has filled. Events move it through its life (see OrderStatus); one that does not fit
    // where it is is refused, leaving it unchanged. Not thread-safe.
    //
    // Acknowledgements and fills reach some venues' clients on separate streams, so an
    // OrderAccepted after the first fill only records the venue's id.
    class Order final {
    public:
        // Nothing unless the quantity is above zero and at the instrument's size precision, the
        // order has a price and a trigger price exactly when its type needs them, at the
        // instrument's price precision, and only a limit order that stays on the book is post-only.
        [[nodiscard]]
        static std::optional<Order> from(const InstrumentSpec& spec, const OrderParams& params, const std::chrono::milliseconds ts_init) {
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
            return Order(spec, params, ts_init);
        }

        // Moves the order on by `event`, or refuses it.
        std::expected<void, OrderError> apply(const OrderEvent& event) {
            return std::visit([this](const auto& concrete) { return apply(concrete); }, event);
        }

        std::expected<void, OrderError> apply(const OrderSubmitted& event) {
            return transition(event.client_order_id, event.ts_event, status() == OrderStatus::Initialized, OrderStatus::Submitted);
        }

        std::expected<void, OrderError> apply(const OrderAccepted& event) {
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
            return transition(event.client_order_id, event.ts_event, true, late ? _status : OrderStatus::Accepted);
        }

        std::expected<void, OrderError> apply(const OrderRejected& event) {
            const bool allowed = _status == OrderStatus::Initialized || _status == OrderStatus::Submitted;
            auto applied = transition(event.client_order_id, event.ts_event, allowed, OrderStatus::Rejected);
            if (applied) {
                _reject_reason = event.reason;
            }
            return applied;
        }

        std::expected<void, OrderError> apply(const OrderTriggered& event) {
            return transition(event.client_order_id, event.ts_event, _status == OrderStatus::Accepted && has_trigger(_params.type), OrderStatus::Triggered);
        }

        std::expected<void, OrderError> apply(const OrderUpdated& event) {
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
            return transition(event.client_order_id, event.ts_event, true, _status);
        }

        std::expected<void, OrderError> apply(const OrderCanceled& event) {
            return transition(event.client_order_id, event.ts_event, scoof::is_open(_status), OrderStatus::Canceled);
        }

        std::expected<void, OrderError> apply(const OrderExpired& event) {
            return transition(event.client_order_id, event.ts_event, scoof::is_open(_status), OrderStatus::Expired);
        }

        std::expected<void, OrderError> apply(const OrderFilled& event) {
            if (event.client_order_id != _params.client_order_id || event.instrument_id != _instrument_id || event.side != _params.side
                || (_venue_order_id && *_venue_order_id != event.venue_order_id)) {
                return std::unexpected(OrderError::WrongOrder);
            }
            if (!scoof::is_open(_status)) {
                return std::unexpected(OrderError::InvalidTransition);
            }
            if (event.last_quantity.raw() == 0 || event.last_quantity.precision() != _size_precision || event.last_price.precision() != _price_precision) {
                return std::unexpected(OrderError::InvalidFill);
            }
            if (std::ranges::contains(_trade_ids, event.trade_id)) {
                return std::unexpected(OrderError::DuplicateFill);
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
            _ts_last = event.ts_event;
            ++_events;
            return {};
        }

        [[nodiscard]]
        const ClientOrderId& client_order_id() const noexcept {
            return _params.client_order_id;
        }

        // The venue's id, once it has accepted or filled the order.
        [[nodiscard]]
        const std::optional<VenueOrderId>& venue_order_id() const noexcept {
            return _venue_order_id;
        }

        [[nodiscard]]
        const InstrumentId& instrument_id() const noexcept {
            return _instrument_id;
        }

        [[nodiscard]]
        OrderSide side() const noexcept {
            return _params.side;
        }

        [[nodiscard]]
        OrderType type() const noexcept {
            return _params.type;
        }

        // The quantity asked for, as last amended.
        [[nodiscard]]
        Quantity<> quantity() const noexcept {
            return _params.quantity;
        }

        [[nodiscard]]
        const std::optional<Price<>>& price() const noexcept {
            return _params.price;
        }

        [[nodiscard]]
        const std::optional<Price<>>& trigger_price() const noexcept {
            return _params.trigger_price;
        }

        [[nodiscard]]
        TimeInForce time_in_force() const noexcept {
            return _params.time_in_force;
        }

        [[nodiscard]]
        bool post_only() const noexcept {
            return _params.post_only;
        }

        [[nodiscard]]
        bool reduce_only() const noexcept {
            return _params.reduce_only;
        }

        [[nodiscard]]
        OrderStatus status() const noexcept {
            return _status;
        }

        [[nodiscard]]
        bool is_open() const noexcept {
            return scoof::is_open(_status);
        }

        [[nodiscard]]
        bool is_closed() const noexcept {
            return scoof::is_closed(_status);
        }

        [[nodiscard]]
        Quantity<> filled_quantity() const noexcept {
            return Quantity<>(_filled, _size_precision);
        }

        // What is left to fill: nothing once the order is closed, whatever had filled.
        [[nodiscard]]
        Quantity<> leaves_quantity() const noexcept {
            return Quantity<>(is_closed() ? 0 : _params.quantity.raw() - _filled, _size_precision);
        }

        // The fills' prices times their quantities, exactly: at the sum of the precisions.
        [[nodiscard]]
        Money<> fill_notional() const noexcept {
            return Money<>(_notional, static_cast<FixedPrecision>(_price_precision + _size_precision));
        }

        // The fills' average price at `precision`, rounded half away from zero; nothing before
        // any fill.
        [[nodiscard]]
        std::optional<Price<>> average_fill_price(const FixedPrecision precision) const noexcept {
            return average_price(fill_notional(), filled_quantity(), precision);
        }

        // At the instrument's price precision.
        [[nodiscard]]
        std::optional<Price<>> average_fill_price() const noexcept {
            return average_fill_price(_price_precision);
        }

        // The fills' trade ids, in the order applied.
        [[nodiscard]]
        const std::vector<TradeId>& trade_ids() const noexcept {
            return _trade_ids;
        }

        // Why it was rejected; empty unless it was.
        [[nodiscard]]
        std::string_view reject_reason() const noexcept {
            return _reject_reason;
        }

        [[nodiscard]]
        std::chrono::milliseconds ts_init() const noexcept {
            return _ts_init;
        }

        // When the last event applied happened; ts_init before any.
        [[nodiscard]]
        std::chrono::milliseconds ts_last() const noexcept {
            return _ts_last;
        }

        // Events applied so far.
        [[nodiscard]]
        std::uint64_t event_count() const noexcept {
            return _events;
        }

    private:
        Order(const InstrumentSpec& spec, const OrderParams& params, const std::chrono::milliseconds ts_init):
            _params(params),
            _instrument_id(spec.id()),
            _price_precision(spec.price_precision()),
            _size_precision(spec.size_precision()),
            _ts_init(ts_init),
            _ts_last(ts_init) {}

        // Moves to `next` when `allowed`, for an event of this order.
        std::expected<void, OrderError> transition(const ClientOrderId& id, const std::chrono::milliseconds ts_event, const bool allowed, const OrderStatus next) {
            if (id != _params.client_order_id) {
                return std::unexpected(OrderError::WrongOrder);
            }
            if (!allowed) {
                return std::unexpected(OrderError::InvalidTransition);
            }
            _status = next;
            _ts_last = ts_event;
            ++_events;
            return {};
        }

        OrderParams _params;
        InstrumentId _instrument_id;
        FixedPrecision _price_precision;
        FixedPrecision _size_precision;
        OrderStatus _status = OrderStatus::Initialized;
        std::optional<VenueOrderId> _venue_order_id;
        FixedValue _filled = 0;
        SignedFixedValue _notional = 0; // at the sum of the precisions
        std::vector<TradeId> _trade_ids;
        std::string _reject_reason;
        std::chrono::milliseconds _ts_init;
        std::chrono::milliseconds _ts_last;
        std::uint64_t _events = 0;
    };
}
