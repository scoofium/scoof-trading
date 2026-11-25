#pragma once

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <expected>
#include <optional>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <variant>
#include <vector>

#include "model/domain/Identifier.h"
#include "model/domain/InstrumentId.h"
#include "model/domain/Money.h"
#include "model/domain/Price.h"
#include "model/domain/Quantity.h"
#include "model/domain/Timestamp.h"
#include "model/instrument/InstrumentSpec.h"
#include "model/order/OrderError.h"
#include "model/order/OrderParams.h"
#include "model/order/OrderSide.h"
#include "model/order/OrderStatus.h"
#include "model/order/OrderType.h"
#include "model/order/TimeInForce.h"
#include "model/order/event/OrderEvent.h"
#include "model/schema/EnumField.h"
#include "model/schema/Field.h"
#include "model/schema/Schema.h"
#include "tools/decimal/FixedValue.h"

namespace scoof {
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
        static std::optional<Order> from(const InstrumentSpec& spec, const OrderParams& params, const LocalTime ts_local);

        // Moves the order on by `event`, or refuses it.
        [[nodiscard]]
        std::expected<void, OrderError> apply(const OrderEvent& event);

        [[nodiscard]]
        std::expected<void, OrderError> apply(const OrderSubmitted& event);

        [[nodiscard]]
        std::expected<void, OrderError> apply(const OrderAccepted& event);

        [[nodiscard]]
        std::expected<void, OrderError> apply(const OrderRejected& event);

        [[nodiscard]]
        std::expected<void, OrderError> apply(const OrderTriggered& event);

        [[nodiscard]]
        std::expected<void, OrderError> apply(const OrderUpdated& event);

        [[nodiscard]]
        std::expected<void, OrderError> apply(const OrderCanceled& event);

        [[nodiscard]]
        std::expected<void, OrderError> apply(const OrderExpired& event);

        [[nodiscard]]
        std::expected<void, OrderError> apply(const OrderFilled& event);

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
        Quantity quantity() const noexcept {
            return _params.quantity;
        }

        [[nodiscard]]
        const std::optional<Price>& price() const noexcept {
            return _params.price;
        }

        [[nodiscard]]
        const std::optional<Price>& trigger_price() const noexcept {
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
        Quantity filled_quantity() const noexcept {
            return Quantity(_filled, _size_precision);
        }

        // What is left to fill: nothing once the order is closed, whatever had filled.
        [[nodiscard]]
        Quantity leaves_quantity() const noexcept {
            return Quantity(is_closed() ? 0 : _params.quantity.raw() - _filled, _size_precision);
        }

        // The fills' prices times their quantities, exactly: at the sum of the precisions.
        [[nodiscard]]
        Money fill_notional() const noexcept {
            return Money(_notional, static_cast<FixedPrecision>(_price_precision + _size_precision));
        }

        // The fills' average price at `precision`, rounded half away from zero; nothing before
        // any fill.
        [[nodiscard]]
        std::optional<Price> average_fill_price(const FixedPrecision precision) const noexcept {
            return average_price(fill_notional(), filled_quantity(), precision);
        }

        // At the instrument's price precision.
        [[nodiscard]]
        std::optional<Price> average_fill_price() const noexcept {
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
        LocalTime ts_local() const noexcept {
            return _ts_local;
        }

        // When the last event applied happened by the venue's clock; nothing before any, or
        // when that event had no venue time, as an OrderSubmitted the engine made has not.
        [[nodiscard]]
        std::optional<VenueTime> ts_last_venue() const noexcept {
            return _ts_last_venue;
        }

        // When the last event applied was made here; ts_local before any.
        [[nodiscard]]
        LocalTime ts_last_local() const noexcept {
            return _ts_last_local;
        }

        // Events applied so far.
        [[nodiscard]]
        std::uint64_t event_count() const noexcept {
            return _events;
        }

    private:
        Order(const InstrumentSpec& spec, const OrderParams& params, const LocalTime ts_local):
            _params(params),
            _instrument_id(spec.id()),
            _price_precision(spec.price_precision()),
            _size_precision(spec.size_precision()),
            _ts_local(ts_local),
            _ts_last_local(ts_local) {}

        // Moves to `next` when `allowed`, for an event of this order.
        [[nodiscard]]
        std::expected<void, OrderError> transition(const ClientOrderId& id, std::optional<VenueTime> ts_venue, LocalTime ts_local, bool allowed, OrderStatus next);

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
        LocalTime _ts_local;
        std::optional<VenueTime> _ts_last_venue{};
        LocalTime _ts_last_local;
        std::uint64_t _events = 0;
    };

    // An order as it is after an event: its terms, where it is in its life and what has filled,
    // a row each time it moves on, so that an order's life is its rows. Written only: an order
    // is made of its events, and its trade ids are its fills'.
    template<>
    struct Schema<Order> {
        static constexpr std::string_view name = "order";

        static constexpr std::tuple fields{
            Field{"client_order_id", [](const Order& order) { return order.client_order_id().value(); }},
            Field{"venue_order_id", [](const Order& order) {
                return order.venue_order_id() ? std::optional(order.venue_order_id()->value()) : std::optional<std::string_view>();
            }},
            Field{"instrument", [](const Order& order) { return order.instrument_id(); }},
            EnumField{"side", [](const Order& order) { return order.side(); }, std::array{OrderSide::Buy, OrderSide::Sell}},
            EnumField{"type", [](const Order& order) { return order.type(); },
                      std::array{OrderType::Market, OrderType::Limit, OrderType::StopMarket, OrderType::StopLimit}},
            EnumField{"time_in_force", [](const Order& order) { return order.time_in_force(); },
                      std::array{TimeInForce::GoodTillCancel, TimeInForce::ImmediateOrCancel, TimeInForce::FillOrKill}},
            EnumField{"status", [](const Order& order) { return order.status(); },
                      std::array{OrderStatus::Initialized, OrderStatus::Submitted, OrderStatus::Accepted, OrderStatus::Triggered, OrderStatus::PartiallyFilled,
                                 OrderStatus::Filled, OrderStatus::Canceled, OrderStatus::Expired, OrderStatus::Rejected}},
            Field{"quantity", [](const Order& order) { return order.quantity(); }},
            Field{"price", [](const Order& order) { return order.price(); }},
            Field{"trigger_price", [](const Order& order) { return order.trigger_price(); }},
            Field{"post_only", [](const Order& order) { return order.post_only(); }},
            Field{"reduce_only", [](const Order& order) { return order.reduce_only(); }},
            Field{"filled_quantity", [](const Order& order) { return order.filled_quantity(); }},
            Field{"average_fill_price", [](const Order& order) { return order.average_fill_price(); }},
            Field{"reject_reason", [](const Order& order) {
                return order.reject_reason().empty() ? std::optional<std::string_view>() : std::optional(order.reject_reason());
            }},
            Field{"events", [](const Order& order) { return order.event_count(); }},
            Field{"ts_created", [](const Order& order) { return order.ts_local(); }},
            Field{"ts_last_venue", [](const Order& order) { return order.ts_last_venue(); }},
            Field{"ts_last_local", [](const Order& order) { return order.ts_last_local(); }},
        };
    };
}
