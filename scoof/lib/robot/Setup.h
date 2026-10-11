#pragma once

#include <cstddef>
#include <expected>
#include <string>
#include <string_view>

#include "bar/AggregationSource.h"
#include "domain/InstrumentId.h"
#include "domain/Quantity.h"
#include "node/VenueError.h"
#include "risk/RiskConfig.h"
#include "robot/OptionError.h"
#include "robot/Robot.h"
#include "robot/StrategyOptions.h"

namespace scoof::robot {
    // What the robot trades, made of its options: the same live and in a backtest, which differ
    // only in what runs the Node and in the venue attached to it. What sets the robot up goes
    // here, so that a backtest stands for the live run of the same options:
    //
    //   plan_of(options)  ->  a node with risk_limits(plan)  ->  set_up(node, venue, plan)
    struct TradingPlan final {
        InstrumentId instrument;
        Quantity<> qty; // the position held, long or short
        std::string bars;
        AggregationSource bar_source = AggregationSource::Internal;
        std::size_t fast = 0;
        std::size_t slow = 0;
    };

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
