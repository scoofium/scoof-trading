#include "robot/setup/Setup.h"

#include <format>
#include <utility>

#include "robot/strategy/StrategyFactory.h"
#include "robot/strategy/StrategyNeeds.h"
#include "robot/strategy/StrategyParam.h"
#include "robot/strategy/StrategyValues.h"

namespace scoof::robot {
    std::expected<TradingPlan, OptionError> plan_of(const StrategyOptions& options, const std::string_view default_instrument, const StrategyRegistry& strategies) {
        const StrategyFactory* strategy = options.strategy ? strategies.find(*options.strategy) : strategies.first();
        if (strategy == nullptr) {
            return std::unexpected(OptionError{OptionErrc::invalid_value, std::format("strategy \"{}\": one of {}", options.strategy.value_or(""), strategies.names())});
        }
        for (const auto& [name, value]: options.params.given()) {
            const StrategyParam* own = strategy->param(name);
            if (own == nullptr) {
                return std::unexpected(OptionError{OptionErrc::conflict, std::format("\"{}\" is no parameter of the strategy {}", name, strategy->name)});
            }
            if (own->flag && value != "true" && value != "false") {
                return std::unexpected(OptionError{OptionErrc::invalid_value, std::format("\"{}\": {} is neither true nor false", name, value)});
            }
        }
        StrategyValues values = strategy->resolve(options.params, default_instrument);
        auto needs = strategy->needs(values);
        if (!needs) {
            return std::unexpected(needs.error());
        }
        return TradingPlan{
            .strategy = strategy,
            .params = std::move(values),
            .instruments = std::move(needs->instruments),
            .risk = std::move(needs->risk),
            .venue_bars = needs->venue_bars,
        };
    }

    std::expected<void, VenueError> set_up(Node& node, Venue& venue, const TradingPlan& plan, output::Reporter& reporter) {
        if (const auto attached = venue.attach(node, plan.instruments); !attached) {
            return attached;
        }
        node.add_strategy(plan.strategy->make(node.context(), plan.params, reporter));
        return {};
    }
}
