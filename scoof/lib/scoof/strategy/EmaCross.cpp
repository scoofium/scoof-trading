#include "scoof/strategy/EmaCross.h"

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <format>
#include <memory>
#include <span>
#include <type_traits>
#include <variant>

#include "engine/indicator/Inputs.h"
#include "scoof/robot/OptionError.h"
#include "scoof/robot/TradingPlan.h"
#include "scoof/robot/WholeNumber.h"

namespace scoof::robot {
    namespace {
        std::string timestamp(const std::chrono::milliseconds time) {
            return std::format("{:%F %T}", std::chrono::floor<std::chrono::seconds>(std::chrono::sys_time<std::chrono::milliseconds>(time)));
        }

        std::string_view side_name(const PositionSide side) noexcept {
            return side == PositionSide::Long ? "long" : side == PositionSide::Short ? "short" : "flat";
        }
    }

    EmaCross::EmaCross(const RobotContext context, Reporter& reporter, const InstrumentId instrument, const Quantity<> qty, const std::string_view bars,
                       const std::size_t fast, const std::size_t slow, const AggregationSource source):
        RobotStrategy("emacross", context),
        _reporter(reporter),
        _instrument(instrument),
        _wanted_qty(qty),
        _bar_type(std::format("{}-{}-LAST-{}", instrument.value(), bars, source == AggregationSource::Internal ? "INTERNAL" : "EXTERNAL")),
        _fast_period(fast),
        _slow_period(slow) {}

    void EmaCross::on_start() {
        const Instrument* instrument = context().instruments.find(_instrument);
        const auto qty = instrument ? spec_of(*instrument).make_quantity(_wanted_qty) : std::nullopt;
        if (!qty || qty->raw() == 0) {
            _reporter.error("{}: not loaded, or {} does not fit its size step; not trading", _instrument.value(), _wanted_qty);
            return;
        }
        _qty = *qty;

        // Quotes for the risk engine to value the orders by, and the bars.
        if (!subscribe<QuoteTick>(_instrument.value()) || !subscribe<Bar>(_bar_type)) {
            _reporter.error("could not subscribe to {}", _bar_type);
            return;
        }
        _fast = bind<Bar>(_bar_type, indicator::Ema(_fast_period), indicator::input::close);
        _slow = bind<Bar>(_bar_type, indicator::Ema(_slow_period), indicator::input::close);
        const bool asked = request<Bar>(_bar_type, {.limit = 3 * _slow_period}, [this](const std::span<const Bar> history) {
            for (const Bar& bar: history) {
                _fast->update(indicator::input::close(bar));
                _slow->update(indicator::input::close(bar));
            }
            _reporter.info("warmed up from {} bars: fast {:.2f}, slow {:.2f}", history.size(), _fast->value(), _slow->value());
        });
        if (!asked) {
            _reporter.error("could not ask for the history of {}; warming up from live bars", _bar_type);
        }
        _reporter.info("trading {} of {} on {} bars, EMA {} against {}", _qty, _instrument.value(), _bar_type, _fast_period, _slow_period);
    }

    void EmaCross::on_stop() {
        const std::size_t canceled = cancel_all(_instrument);
        const Position* held = position(_instrument);
        if (held == nullptr || held->side() == PositionSide::Flat) {
            _reporter.info("stopping: {} orders canceled, flat", canceled);
            return;
        }
        const auto side = held->side() == PositionSide::Long ? OrderSide::Sell : OrderSide::Buy;
        _reporter.info("stopping: {} orders canceled, closing {} {}", canceled, side_name(held->side()), held->quantity());
        report(market(_instrument, side, held->quantity(), true));
    }

    void EmaCross::on_bar(const Bar& bar) {
        if (_fast == nullptr || !_fast->ready() || !_slow->ready()) {
            return;
        }
        const bool above = _fast->value() > _slow->value();
        _reporter.detail("{} close {}  fast {:.2f}  slow {:.2f}", timestamp(bar.ts_event()), bar.close(), _fast->value(), _slow->value());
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
                _reporter.info("  order {} filled {} at {}", order.client_order_id().value(), concrete.last_quantity, concrete.last_price);
            } else if constexpr (std::is_same_v<E, OrderRejected>) {
                _reporter.info("  order {} rejected: {}", order.client_order_id().value(), concrete.reason);
            } else if constexpr (std::is_same_v<E, OrderAccepted>) {
                _reporter.info("  order {} accepted as {}", order.client_order_id().value(), concrete.venue_order_id.value());
            }
        }, event);
    }

    void EmaCross::on_position(const Position& position) {
        _reporter.info("  position {} {} {}", position.instrument_id().value(), side_name(position.side()), position.quantity());
    }

    // Not while an order of its own is open, as it would trade on top of it.
    void EmaCross::hold(const int direction) {
        if (!open_orders().empty()) {
            _reporter.info("  an order is still open; holding");
            return;
        }
        const Position* held = position(_instrument);
        std::int64_t current = 0; // in raw units of the size step
        if (held != nullptr && held->side() != PositionSide::Flat) {
            const auto at_step = spec_of(*context().instruments.find(_instrument)).make_quantity(held->quantity());
            if (!at_step) {
                _reporter.error("  the position {} does not fit the size step; not trading", held->quantity());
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
        _reporter.info("  {} {} to go {}", side == OrderSide::Buy ? "buying" : "selling", size, direction > 0 ? "long" : "short");
        report(market(_instrument, side, size));
    }

    void EmaCross::report(const OrderResult& result) {
        if (!result) {
            _reporter.error("  the order was not submitted: execution engine error {}", static_cast<int>(result.error()));
        }
    }

    namespace {
        // A period of bars: a whole number above zero.
        std::expected<std::size_t, OptionError> period_of(const StrategyFactory& factory, const StrategyValues& values, const std::string_view name) {
            const std::string_view text = factory.value(values, name);
            const auto period = whole_number<std::size_t>(text);
            if (!period || *period == 0) {
                return std::unexpected(OptionError{OptionErrc::invalid_value, std::format("--{} {}: a period of bars", name, text)});
            }
            return *period;
        }
    }

    StrategyFactory ema_cross_factory() {
        StrategyFactory factory{
            .name = "emacross",
            .about = "long while a fast EMA of the bars' closes is above a slow one, short while below",
            .params = {{.name = "fast", .fallback = "9", .help = "the fast average's period, in bars"},
                       {.name = "slow", .fallback = "21", .help = "the slow average's period, in bars, longer than the fast"}},
            .check = {},
            .make = {},
        };
        // Both read their options through a copy of the factory's own declaration of them.
        const StrategyFactory declared = factory;
        factory.check = [declared](const StrategyValues& values) -> std::expected<void, OptionError> {
            const auto fast = period_of(declared, values, "fast");
            const auto slow = period_of(declared, values, "slow");
            if (!fast || !slow) {
                return std::unexpected(fast ? slow.error() : fast.error());
            }
            if (*slow <= *fast) {
                return std::unexpected(OptionError{OptionErrc::conflict, std::format("the slow period, {}, must be longer than the fast one, {}", *slow, *fast)});
            }
            return {};
        };
        factory.make = [declared](const RobotContext context, const TradingPlan& plan, const StrategyValues& values, Reporter& reporter) {
            // check() let the values pass, so both periods are there.
            const std::size_t fast = period_of(declared, values, "fast").value_or(1);
            const std::size_t slow = period_of(declared, values, "slow").value_or(2);
            return std::unique_ptr<RobotStrategy>(std::make_unique<EmaCross>(context, reporter, plan.instrument, plan.qty, plan.bars, fast, slow, plan.bar_source));
        };
        return factory;
    }
}
