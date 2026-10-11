#include "scoof/robot/Setup.h"

#include <array>
#include <chrono>
#include <format>

#include "protocol/common/DecimalText.h"

namespace scoof::robot {
    std::expected<TradingPlan, OptionError> plan_of(const StrategyOptions& options, const std::string_view default_instrument, const StrategyRegistry& strategies) {
        const auto strategy = check(options, strategies);
        if (!strategy) {
            return std::unexpected(strategy.error());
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
            .strategy = *strategy,
            .params = options.params,
        };
    }

    RiskConfig risk_limits(const TradingPlan& plan) {
        using namespace std::chrono_literals;
        return RiskConfig{
            .limits = {.max_order_quantity = Quantity<>(2 * plan.qty.raw(), plan.qty.precision()), .max_position_quantity = plan.qty, .max_open_orders = 2},
            .submit_rate = RateLimit{.count = 10, .interval = 1min},
        };
    }

    std::expected<void, VenueError> set_up(Node& node, Venue& venue, const TradingPlan& plan, Reporter& reporter) {
        if (const auto attached = venue.attach(node, std::array{plan.instrument}); !attached) {
            return attached;
        }
        node.add_strategy(plan.strategy->make(node.context(), plan, plan.params, reporter));
        return {};
    }
}
