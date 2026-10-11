#pragma once

#include <vector>

#include "engine/risk/RiskConfig.h"
#include "model/domain/InstrumentId.h"

namespace scoof::robot {
    // What running a strategy with given options takes, as its factory says: what whatever runs
    // it must provide before it starts.
    struct StrategyNeeds final {
        // The instruments it trades or watches: the venues are attached for these.
        std::vector<InstrumentId> instruments{};
        // The limits it is to be held to, for the node's risk engine: its own to say, as they
        // go by its size.
        RiskConfig risk{};
        // It takes bars of the venue's own, which a backtest of ticks has not.
        bool venue_bars = false;
    };
}
