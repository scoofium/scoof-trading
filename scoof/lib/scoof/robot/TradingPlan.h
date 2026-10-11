#pragma once

#include <string>

#include "model/bar/AggregationSource.h"
#include "model/domain/InstrumentId.h"
#include "model/domain/Quantity.h"
#include "scoof/strategy/StrategyFactory.h"
#include "scoof/strategy/StrategyValues.h"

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
        // The strategy that trades it, of the registry the plan was made with, which must
        // outlive the plan, and the options of its own, which it has checked.
        const StrategyFactory* strategy = nullptr;
        StrategyValues params{};
    };
}
