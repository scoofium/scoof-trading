#pragma once

#include "engine/bus/MessageBus.h"
#include "engine/data/DataEngine.h"
#include "engine/execution/ExecutionEngine.h"
#include "engine/time/Clock.h"
#include "model/DataTraits.h"
#include "model/instrument/Instruments.h"

namespace scoof {
    // What a Strategy works through, given by what runs it, live or in a backtest: the data
    // engine it subscribes and requests through, the bus the data comes on, the execution engine
    // its orders go through, the instruments they are made for, and the clock it keeps time by.
    // Each must outlive the strategy.
    template<MarketData... Ts>
    struct StrategyContext final {
        DataEngine<Ts...>& data;
        MessageBus<Ts...>& bus;
        ExecutionEngine& execution;
        const Instruments& instruments;
        Clock& clock;
    };
}
