#pragma once

#include <expected>
#include <string_view>

#include "engine/node/VenueError.h"
#include "engine/risk/RiskConfig.h"
#include "scoof/report/Reporter.h"
#include "scoof/robot/OptionError.h"
#include "scoof/robot/Robot.h"
#include "scoof/robot/StrategyOptions.h"
#include "scoof/robot/TradingPlan.h"
#include "scoof/strategy/BuiltinStrategies.h"
#include "scoof/strategy/StrategyRegistry.h"

namespace scoof::robot {
    // The plan `options` ask for, of `default_instrument` if they name none, traded by a
    // strategy of `strategies`, which must outlive the plan; why not, for what is no instrument
    // id or no quantity above zero, or as check() says.
    [[nodiscard]]
    std::expected<TradingPlan, OptionError> plan_of(const StrategyOptions& options, std::string_view default_instrument,
                                                    const StrategyRegistry& strategies = builtin_strategies());

    // The risk limits the plan is held to, for the node's risk engine: those of the strategy's
    // size, so that an order flips the position at most, and a few a minute.
    [[nodiscard]]
    RiskConfig risk_limits(const TradingPlan& plan);

    // Attaches `venue` to `node` for the plan's instrument, and adds the plan's strategy, which
    // says what it does to `reporter`: that must outlive the node. `node` should have been made
    // with risk_limits(plan). Why not, if the venue refuses.
    [[nodiscard]]
    std::expected<void, VenueError> set_up(Node& node, Venue& venue, const TradingPlan& plan, Reporter& reporter);
}
