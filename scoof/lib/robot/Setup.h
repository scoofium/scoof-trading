#pragma once

#include <expected>
#include <string_view>

#include "node/VenueError.h"
#include "risk/RiskConfig.h"
#include "robot/OptionError.h"
#include "robot/Robot.h"
#include "robot/StrategyOptions.h"
#include "robot/TradingPlan.h"

namespace scoof::robot {
    // The plan `options` ask for, of `default_instrument` if they name none; why not, for what
    // is no instrument id or no quantity above zero, or as check() says.
    [[nodiscard]]
    std::expected<TradingPlan, OptionError> plan_of(const StrategyOptions& options, std::string_view default_instrument);

    // The risk limits the plan is held to, for the node's risk engine: those of the strategy's
    // size, so that an order flips the position at most, and a few a minute.
    [[nodiscard]]
    RiskConfig risk_limits(const TradingPlan& plan);

    // Attaches `venue` to `node` for the plan's instrument, and adds the strategy that trades
    // it. `node` should have been made with risk_limits(plan). Why not, if the venue refuses.
    [[nodiscard]]
    std::expected<void, VenueError> set_up(Node& node, Venue& venue, const TradingPlan& plan);
}
