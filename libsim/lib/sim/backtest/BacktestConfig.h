#pragma once

#include <chrono>
#include <cstddef>
#include <optional>

#include "engine/data/DataEngineConfig.h"
#include "engine/risk/RiskConfig.h"

namespace scoof::sim {
    struct BacktestConfig final {
        // When the strategies start: the data before it only warms up the venues and the
        // history requests are answered from. At the first item's time if not given.
        std::optional<std::chrono::milliseconds> start{};
        // Data after it is not replayed; the clock runs on to it, firing the timers due.
        std::optional<std::chrono::milliseconds> end{};
        // The risk engine's, if there is to be one. It values orders at the last quote's mid,
        // else the last trade's price.
        std::optional<RiskConfig> risk{};
        DataEngineConfig data{};
        // How often the venues' accounts are valued for their equity curves, besides after each
        // fill, which always is; zero for after fills only.
        std::chrono::milliseconds equity_every{60'000};
        // The replayed items kept of each type and instrument, the newest, for the strategies'
        // history requests: what bounds a backtest's memory whatever its data's length. A
        // request reaching further back is answered with what is left; 0 keeps none.
        std::size_t history{10'000};
    };
}
