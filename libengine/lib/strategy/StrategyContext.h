#pragma once

#include "DataTraits.h"
#include "bus/MessageBus.h"
#include "data/DataEngine.h"
#include "time/Clock.h"

namespace scoof {
    // What a Strategy works through, given by what runs it, live or in a backtest: the data
    // engine it subscribes and requests through, the bus the data comes on, and the clock it
    // keeps time by. Each must outlive the strategy. The execution engine joins them when there
    // is one.
    template<MarketData... Ts>
    struct StrategyContext final {
        DataEngine<Ts...>& data;
        MessageBus<Ts...>& bus;
        Clock& clock;
    };
}
