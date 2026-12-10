#pragma once

#include <string>
#include <vector>

#include "engine/risk/RiskConfig.h"
#include "model/domain/InstrumentId.h"
#include "robot/strategy/StrategyFactory.h"
#include "robot/strategy/StrategyValues.h"

namespace scoof::robot {
    // What the robot runs, made of its options: a strategy, the values of its options, and what
    // running it takes, as the strategy says. The same live and in a backtest, which differ
    // only in what runs the Node and in the venue attached to it. What sets the robot up goes
    // through it, so that a backtest stands for the live run of the same options:
    //
    //   plan_of(options)  ->  a node with plan.risk  ->  set_up(node, venue, plan)
    struct TradingPlan final {
        // The strategy, of the registry the plan was made with, which must outlive the plan.
        const StrategyFactory* strategy = nullptr;
        // Every option of the strategy's, as given or at its fallback: what it is made with.
        StrategyValues params{};
        // What the strategy needs with those; see StrategyNeeds.
        std::vector<InstrumentId> instruments{};
        RiskConfig risk{};
        bool venue_bars = false;

        // Its instruments, named for the user, as "BTCUSDT-LINEAR.BYBIT, ETHUSDT-LINEAR.BYBIT";
        // "no instrument" without any. What both runners say they trade.
        [[nodiscard]]
        std::string traded() const {
            std::string out;
            for (const InstrumentId& instrument: instruments) {
                out += out.empty() ? "" : ", ";
                out += instrument.value();
            }
            return out.empty() ? "no instrument" : out;
        }
    };
}
