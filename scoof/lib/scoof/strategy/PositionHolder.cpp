#include "scoof/strategy/PositionHolder.h"

#include <cstddef>
#include <cstdint>
#include <type_traits>
#include <variant>

#include "model/instrument/Instruments.h"
#include "model/order/OrderSide.h"
#include "model/order/TimeInForce.h"
#include "model/position/PositionSide.h"

namespace scoof::strategies {
    namespace {
        std::string_view side_name(const PositionSide side) noexcept {
            return side == PositionSide::Long ? "long" : side == PositionSide::Short ? "short" : "flat";
        }
    }

    PositionHolder::PositionHolder(const std::string_view id, const RobotContext context, Reporter& reporter, const InstrumentId instrument, const Quantity<> qty):
        RobotStrategy(id, context),
        _reporter(reporter),
        _instrument(instrument),
        _wanted_qty(qty) {}

    bool PositionHolder::size_up() {
        const Instrument* instrument = context().instruments.find(_instrument);
        const auto qty = instrument ? spec_of(*instrument).make_quantity(_wanted_qty) : std::nullopt;
        if (!qty || qty->raw() == 0) {
            _reporter.error("{}: not loaded, or {} does not fit its size step; not trading", _instrument.value(), _wanted_qty);
            return false;
        }
        _qty = *qty;
        return true;
    }

    void PositionHolder::on_stop() {
        const std::size_t canceled = cancel_all(_instrument);
        const Position* held = position(_instrument);
        if (held == nullptr || held->side() == PositionSide::Flat) {
            _reporter.info("stopping: {} orders canceled, flat", canceled);
            return;
        }
        const auto side = held->side() == PositionSide::Long ? OrderSide::Sell : OrderSide::Buy;
        _reporter.info("stopping: {} orders canceled, closing {} {}", canceled, side_name(held->side()), held->quantity());
        if (!submitted(market(_instrument, side, held->quantity(), true))) {
            _reporter.error("  the position is left open");
        }
    }

    void PositionHolder::on_order_event(const Order& order, const OrderEvent& event) {
        std::visit([&]<typename E>(const E& concrete) {
            if constexpr (std::is_same_v<E, OrderFilled>) {
                _reporter.info("  order {} filled {} at {}", order.client_order_id().value(), concrete.last_quantity, concrete.last_price);
            } else if constexpr (std::is_same_v<E, OrderRejected>) {
                _reporter.info("  order {} rejected: {}", order.client_order_id().value(), concrete.reason);
            } else if constexpr (std::is_same_v<E, OrderCanceled>) {
                _reporter.info("  order {} canceled", order.client_order_id().value());
            } else if constexpr (std::is_same_v<E, OrderAccepted>) {
                _reporter.info("  order {} accepted as {}", order.client_order_id().value(), concrete.venue_order_id.value());
            }
        }, event);
    }

    void PositionHolder::on_position(const Position& position) {
        _reporter.info("  position {} {} {}", position.instrument_id().value(), side_name(position.side()), position.quantity());
    }

    bool PositionHolder::hold(const int direction) {
        if (!open_orders().empty()) {
            _reporter.info("  an order is still open; holding");
            return false;
        }
        const Position* held = position(_instrument);
        std::int64_t current = 0; // in raw units of the size step
        if (held != nullptr && held->side() != PositionSide::Flat) {
            const auto at_step = spec_of(*context().instruments.find(_instrument)).make_quantity(held->quantity());
            if (!at_step) {
                _reporter.error("  the position {} does not fit the size step; not trading", held->quantity());
                return false;
            }
            current = static_cast<std::int64_t>(at_step->raw()) * (held->side() == PositionSide::Long ? 1 : -1);
        }
        const std::int64_t delta = direction * static_cast<std::int64_t>(_qty.raw()) - current;
        if (delta == 0) {
            return true;
        }
        const auto side = delta > 0 ? OrderSide::Buy : OrderSide::Sell;
        const Quantity<> size(static_cast<FixedValue>(delta > 0 ? delta : -delta), _qty.precision());
        _reporter.info("  {} {} to go {}", to_string(side), size, direction > 0 ? "long" : direction < 0 ? "short" : "flat");
        return submitted(market(_instrument, side, size, direction == 0));
    }

    bool PositionHolder::rest_out(const Price<> price) {
        const Position* held = position(_instrument);
        if (held == nullptr || held->side() == PositionSide::Flat) {
            return false;
        }
        if (!open_orders().empty()) {
            _reporter.info("  an order is still open; holding");
            return false;
        }
        const auto size = spec_of(*context().instruments.find(_instrument)).make_quantity(held->quantity());
        if (!size) {
            _reporter.error("  the position {} does not fit the size step; not trading", held->quantity());
            return false;
        }
        const auto side = held->side() == PositionSide::Long ? OrderSide::Sell : OrderSide::Buy;
        _reporter.info("  {} {} at {} to go flat", side == OrderSide::Sell ? "offering" : "bidding for", *size, price);
        return submitted(limit(_instrument, side, *size, price, TimeInForce::GoodTillCancel, true, true));
    }

    bool PositionHolder::submitted(const OrderResult& result) {
        if (!result) {
            _reporter.error("  the order was not submitted: execution engine error {}", static_cast<int>(result.error()));
            return false;
        }
        return true;
    }
}
