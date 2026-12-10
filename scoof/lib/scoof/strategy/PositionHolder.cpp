#include "scoof/strategy/PositionHolder.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <variant>

#include "engine/execution/ExecutionEngineError.h"
#include "model/instrument/CurrencyPair.h"
#include "model/instrument/Instruments.h"
#include "model/order/OrderSide.h"
#include "model/position/PositionSide.h"
#include "tools/decimal/details/MathUtils.h"
#include "tools/OneOf.h"
#include "tools/Overloaded.h"

namespace scoof::strategies {
    PositionHolder::PositionHolder(const std::string_view id, const RobotContext context, Reporter& reporter, const InstrumentId instrument, const Quantity qty):
        RobotStrategy(id, context),
        _reporter(reporter),
        _instrument(instrument),
        _wanted_qty(qty) {}

    bool PositionHolder::size_up() {
        const Instrument* instrument = context().instruments.find(_instrument);
        const InstrumentSpec* spec = instrument ? &spec_of(*instrument) : nullptr;
        const auto qty = spec ? spec->make_quantity(_wanted_qty) : std::nullopt;
        const auto min_qty = spec ? spec->make_quantity(spec->min_quantity()) : std::nullopt;
        if (!qty || !min_qty || qty->raw() == 0 || qty->raw() % spec->size_increment().raw() != 0) {
            _reporter.error("{}: not loaded, or {} does not fit its size step; not trading", _instrument.value(), _wanted_qty);
            return false;
        }
        _qty = *qty;
        _step = spec->size_increment();
        _min_qty = *min_qty;
        if (const auto* pair = std::get_if<CurrencyPair>(instrument)) {
            _pair = true;
            _base = std::string(pair->base_currency().symbol());
        }
        return true;
    }

    void PositionHolder::on_stop() {
        const std::size_t canceled = cancel_all(_instrument);
        const Position* held = position(_instrument);
        const std::int64_t open = held != nullptr ? tradeable(*held) : 0;
        const FixedValue size = static_cast<FixedValue>(open > 0 ? open : -open);
        if (size == 0 || size < _min_qty.raw()) {
            if (held != nullptr && held->is_open()) {
                _reporter.info("stopping: {} orders canceled, {} {} left, less than an order can close", canceled, to_string(held->side()), held->quantity());
            } else {
                _reporter.info("stopping: {} orders canceled, flat", canceled);
            }
            return;
        }
        const auto side = open > 0 ? OrderSide::Sell : OrderSide::Buy;
        const Quantity closing(size, _step.precision());
        _reporter.info("stopping: {} orders canceled, closing {} {}", canceled, to_string(held->side()), closing);
        // Reduce-only is for contracts: a pair's sell is held to what is held anyway.
        if (!submitted(market(_instrument, side, closing, !_pair))) {
            _reporter.error("  the position is left open");
        }
    }

    void PositionHolder::on_order_event(const Order& order, const OrderEvent& event) {
        std::visit(Overloaded{
            [&](const OrderFilled& filled) {
                _reporter.info("  order {} filled {} at {}", order.client_order_id().value(), filled.last_quantity, filled.last_price);
                if (_pair && filled.commission_currency.symbol() == _base && filled.commission.raw() > 0) {
                    _fees_taken += in_steps(filled.commission);
                }
            },
            [&](const OrderRejected& rejected) {
                _reporter.info("  order {} rejected: {}", order.client_order_id().value(), rejected.reason);
            },
            [&](const OrderCanceled&) {
                _reporter.info("  order {} canceled", order.client_order_id().value());
            },
            [&](const OrderAccepted& accepted) {
                _reporter.info("  order {} accepted as {}", order.client_order_id().value(), accepted.venue_order_id.value());
            },
            // Steps on the way, of no news to whoever watches the position.
            [](const OneOf<OrderSubmitted, OrderTriggered, OrderUpdated, OrderExpired> auto&) {},
        }, event);
    }

    void PositionHolder::on_position(const Position& position) {
        _reporter.info("  position {} {} {}", position.instrument_id().value(), to_string(position.side()), position.quantity());
        if (position.instrument_id() == _instrument && tradeable(position) == 0) {
            _fees_taken = 0; // what the next long is short of is its own fees
        }
    }

    PositionHolder::Hold PositionHolder::hold(const int asked) {
        int direction = asked;
        if (waiting_for_orders()) {
            return Hold::waiting;
        }
        if (direction < 0 && _pair) {
            if (!_said_no_short) {
                _reporter.info("  {} is a pair, which is not sold short: holding none instead", _instrument.value());
                _said_no_short = true;
            }
            direction = 0;
        }
        const Position* held = position(_instrument);
        const std::int64_t current = held != nullptr ? tradeable(*held) : 0; // in raw units of the size step's precision
        const std::int64_t delta = direction * static_cast<std::int64_t>(_qty.raw()) - current;
        // A long of a pair is short of the size by the fees its buys paid in the base currency,
        // up to the step, which buying again would pay again.
        const auto step = static_cast<std::int64_t>(_step.raw());
        const std::int64_t fees_at_step = (_fees_taken + step - 1) / step * step;
        const bool fees_took_it = _pair && direction > 0 && current > 0 && delta > 0 && delta <= fees_at_step;
        if (delta == 0 || std::cmp_less(delta > 0 ? delta : -delta, _min_qty.raw()) || fees_took_it) {
            return Hold::done;
        }
        const auto side = delta > 0 ? OrderSide::Buy : OrderSide::Sell;
        const Quantity size(static_cast<FixedValue>(delta > 0 ? delta : -delta), _qty.precision());
        _reporter.info("  {} {} to go {}", to_string(side), size, direction > 0 ? "long" : direction < 0 ? "short" : "flat");
        return submitted(market(_instrument, side, size, direction == 0 && !_pair)) ? Hold::done : Hold::refused;
    }

    std::int64_t PositionHolder::tradeable(const Position& position) const noexcept {
        const auto step = static_cast<std::int64_t>(_step.raw());
        const auto held = static_cast<std::int64_t>(position.quantity().raw());
        const std::int64_t at_step = step > 0 ? held - held % step : held;
        return position.side() == PositionSide::Short ? -at_step : at_step;
    }

    std::int64_t PositionHolder::in_steps(const Money amount) const noexcept {
        // Up, at the step's precision: a fee finer than it still takes a unit of what can be sold.
        const FixedPrecision to = _step.precision();
        if (amount.precision() <= to) {
            const auto exact = rescale(amount, to);
            return exact ? exact->raw() : 0;
        }
        const std::size_t drop = amount.precision() - to;
        if (drop > 18) {
            return 1;
        }
        const auto factor = static_cast<SignedFixedValue>(scoof::details::POW10_U64[drop]);
        return (amount.raw() + factor - 1) / factor;
    }

    bool PositionHolder::submitted(const OrderResult& result) {
        if (!result) {
            _reporter.error("  the order was not submitted: {}", to_string(result.error()));
            return false;
        }
        return true;
    }
}
