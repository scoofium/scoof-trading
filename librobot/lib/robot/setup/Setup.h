#pragma once

#include <expected>
#include <string_view>

#include "engine/node/VenueError.h"
#include "output/report/Reporter.h"
#include "robot/Robot.h"
#include "robot/setup/OptionError.h"
#include "robot/setup/StrategyOptions.h"
#include "robot/setup/TradingPlan.h"
#include "robot/strategy/StrategyRegistry.h"

namespace scoof::robot {
    // The plan `options` ask for: the strategy they name, of `strategies`, which must outlive
    // the plan, with its parameters resolved, an instrument not given being
    // `default_instrument`, the program's, if there is one. Why not: a strategy there is none
    // of, a parameter given that the strategy has not, one that should be true or false and
    // is not, or what the strategy says of its own.
    [[nodiscard]]
    std::expected<TradingPlan, OptionError> plan_of(const StrategyOptions& options, std::string_view default_instrument, const StrategyRegistry& strategies);

    // Attaches `venue` to `node` for the plan's instruments, and adds the plan's strategy,
    // which says what it does to `reporter`: that must outlive the node. `node` should have
    // been made with the plan's risk limits. Why not, if the venue refuses.
    [[nodiscard]]
    std::expected<void, VenueError> set_up(Node& node, Venue& venue, const TradingPlan& plan, output::Reporter& reporter);
}
