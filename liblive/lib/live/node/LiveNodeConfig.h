#pragma once

#include <chrono>
#include <optional>

#include "engine/data/DataEngineConfig.h"
#include "engine/risk/RiskConfig.h"

namespace scoof::live {
    struct LiveNodeConfig final {
        // The risk engine's, if there is to be one: for live trading, there should. It values
        // orders at the last quote's mid, else the last trade's price, so subscribe to one of
        // them for each instrument traded.
        std::optional<RiskConfig> risk{};
        DataEngineConfig data{};
        // How often it looks, after start(), whether the clients are ready.
        std::chrono::milliseconds ready_poll = std::chrono::milliseconds(100);
    };
}
