#include "EmaCross.h"

#include <chrono>
#include <cstdint>
#include <format>
#include <print>
#include <span>
#include <type_traits>
#include <variant>

#include "indicator/Inputs.h"

namespace scoof::robot {
    namespace {
        std::string timestamp(const std::chrono::milliseconds time) {
            return std::format("{:%F %T}", std::chrono::floor<std::chrono::seconds>(std::chrono::sys_time<std::chrono::milliseconds>(time)));
        }

        std::string_view side_name(const PositionSide side) noexcept {
            return side == PositionSide::Long ? "long" : side == PositionSide::Short ? "short" : "flat";
        }
    }

    EmaCross::EmaCross(const RobotContext context, const InstrumentId instrument, const Quantity<> qty, const std::string_view bars, const std::size_t fast,
                       const std::size_t slow, const AggregationSource source):
        RobotStrategy("emacross", context),
        _instrument(instrument),
        _wanted_qty(qty),
        _bar_type(std::format("{}-{}-LAST-{}", instrument.value(), bars, source == AggregationSource::Internal ? "INTERNAL" : "EXTERNAL")),
        _fast_period(fast),
        _slow_period(slow) {}

    void EmaCross::on_start() {
        const Instrument* instrument = context().instruments.find(_instrument);
        const auto qty = instrument ? spec_of(*instrument).make_quantity(_wanted_qty) : std::nullopt;
        if (!qty || qty->raw() == 0) {
            std::println(stderr, "{}: not loaded, or {} does not fit its size step; not trading", _instrument.value(), _wanted_qty);
            return;
        }
        _qty = *qty;

        // Quotes for the risk engine to value the orders by, and the bars.
        if (!subscribe<QuoteTick>(_instrument.value()) || !subscribe<Bar>(_bar_type)) {
            std::println(stderr, "could not subscribe to {}", _bar_type);
            return;
        }
        _fast = bind<Bar>(_bar_type, indicator::Ema(_fast_period), indicator::input::close);
        _slow = bind<Bar>(_bar_type, indicator::Ema(_slow_period), indicator::input::close);
        const bool asked = request<Bar>(_bar_type, {.limit = 3 * _slow_period}, [this](const std::span<const Bar> history) {
            for (const Bar& bar: history) {
                _fast->update(indicator::input::close(bar));
                _slow->update(indicator::input::close(bar));
            }
            std::println("warmed up from {} bars: fast {:.2f}, slow {:.2f}", history.size(), _fast->value(), _slow->value());
        });
        if (!asked) {
            std::println(stderr, "could not ask for the history of {}; warming up from live bars", _bar_type);
        }
        std::println("trading {} of {} on {} bars, EMA {} against {}", _qty, _instrument.value(), _bar_type, _fast_period, _slow_period);
    }

    void EmaCross::on_stop() {
        const std::size_t canceled = cancel_all(_instrument);
        const Position* held = position(_instrument);
        if (held == nullptr || held->side() == PositionSide::Flat) {
            std::println("stopping: {} orders canceled, flat", canceled);
            return;
        }
        const auto side = held->side() == PositionSide::Long ? OrderSide::Sell : OrderSide::Buy;
        std::println("stopping: {} orders canceled, closing {} {}", canceled, side_name(held->side()), held->quantity());
        report(market(_instrument, side, held->quantity(), true));
    }

    void EmaCross::on_bar(const Bar& bar) {
        if (_fast == nullptr || !_fast->ready() || !_slow->ready()) {
            return;
        }
        const bool above = _fast->value() > _slow->value();
        std::println("{} close {}  fast {:.2f}  slow {:.2f}", timestamp(bar.ts_event()), bar.close(), _fast->value(), _slow->value());
        const bool crossed = _above.has_value() && *_above != above;
        const bool first = !_above.has_value();
        _above = above;
        if (crossed || first) {
            hold(above ? 1 : -1);
        }
    }

    void EmaCross::on_order_event(const Order& order, const OrderEvent& event) {
        std::visit([&]<typename E>(const E& concrete) {
            if constexpr (std::is_same_v<E, OrderFilled>) {
                std::println("  order {} filled {} at {}", order.client_order_id().value(), concrete.last_quantity, concrete.last_price);
            } else if constexpr (std::is_same_v<E, OrderRejected>) {
                std::println("  order {} rejected: {}", order.client_order_id().value(), concrete.reason);
            } else if constexpr (std::is_same_v<E, OrderAccepted>) {
                std::println("  order {} accepted as {}", order.client_order_id().value(), concrete.venue_order_id.value());
            }
        }, event);
    }

    void EmaCross::on_position(const Position& position) {
        std::println("  position {} {} {}", position.instrument_id().value(), side_name(position.side()), position.quantity());
    }

    // Not while an order of its own is open, as it would trade on top of it.
    void EmaCross::hold(const int direction) {
        if (!open_orders().empty()) {
            std::println("  an order is still open; holding");
            return;
        }
        const Position* held = position(_instrument);
        std::int64_t current = 0; // in raw units of the size step
        if (held != nullptr && held->side() != PositionSide::Flat) {
            const auto at_step = spec_of(*context().instruments.find(_instrument)).make_quantity(held->quantity());
            if (!at_step) {
                std::println(stderr, "  the position {} does not fit the size step; not trading", held->quantity());
                return;
            }
            current = static_cast<std::int64_t>(at_step->raw()) * (held->side() == PositionSide::Long ? 1 : -1);
        }
        const std::int64_t delta = direction * static_cast<std::int64_t>(_qty.raw()) - current;
        if (delta == 0) {
            return;
        }
        const auto side = delta > 0 ? OrderSide::Buy : OrderSide::Sell;
        const Quantity<> size(static_cast<FixedValue>(delta > 0 ? delta : -delta), _qty.precision());
        std::println("  {} {} to go {}", side == OrderSide::Buy ? "buying" : "selling", size, direction > 0 ? "long" : "short");
        report(market(_instrument, side, size));
    }

    void EmaCross::report(const OrderResult& result) {
        if (!result) {
            std::println(stderr, "  the order was not submitted: execution engine error {}", static_cast<int>(result.error()));
        }
    }
}
