#pragma once

#include <cstddef>
#include <string>

#include "bar/AggregationSource.h"
#include "domain/InstrumentId.h"
#include "domain/Quantity.h"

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
}
