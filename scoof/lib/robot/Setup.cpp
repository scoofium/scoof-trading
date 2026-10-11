#include "Setup.h"

#include <array>
#include <chrono>
#include <format>
#include <memory>

#include "common/DecimalText.h"
#include "strategy/EmaCross.h"

namespace scoof::robot {
    std::expected<TradingPlan, OptionError> plan_of(const StrategyOptions& options, const std::string_view default_instrument) {
        if (const auto checked = check(options); !checked) {
            return std::unexpected(checked.error());
        }
        const std::string id = options.instrument.value_or(std::string(default_instrument));
        const auto instrument = InstrumentId::from(id);
        if (!instrument) {
            return std::unexpected(OptionError{OptionErrc::invalid_value, std::format("{} is no instrument id", id)});
        }
        const auto qty = protocol::parse_decimal(options.qty);
        if (!qty || qty->raw() <= 0) {
            return std::unexpected(OptionError{OptionErrc::invalid_value, std::format("{} is no quantity", options.qty)});
        }
        return TradingPlan{
            .instrument = *instrument,
            .qty = Quantity<>(static_cast<FixedValue>(qty->raw()), qty->precision()),
            .bars = options.bars,
            .bar_source = options.venue_bars ? AggregationSource::External : AggregationSource::Internal,
            .fast = options.fast,
            .slow = options.slow,
        };
    }

    RiskConfig risk_limits(const TradingPlan& plan) {
        using namespace std::chrono_literals;
        return RiskConfig{
            .limits = {.max_order_quantity = Quantity<>(2 * plan.qty.raw(), plan.qty.precision()), .max_position_quantity = plan.qty, .max_open_orders = 2},
            .submit_rate = RateLimit{.count = 10, .interval = 1min},
        };
    }

    std::expected<void, VenueError> set_up(Node& node, Venue& venue, const TradingPlan& plan) {
        if (const auto attached = venue.attach(node, std::array{plan.instrument}); !attached) {
            return attached;
        }
        node.add_strategy(std::make_unique<EmaCross>(node.context(), plan.instrument, plan.qty, plan.bars, plan.fast, plan.slow, plan.bar_source));
        return {};
    }
}
