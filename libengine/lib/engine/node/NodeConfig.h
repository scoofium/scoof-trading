#pragma once

#include <optional>

#include "engine/data/DataEngineConfig.h"
#include "engine/risk/RiskConfig.h"

namespace scoof {
    struct NodeConfig final {
        // The risk engine's, if there is to be one. It values orders at the last quote's mid,
        // else the last trade's price, so subscribe to one of them for each instrument traded.
        std::optional<RiskConfig> risk{};
        DataEngineConfig data{};
    };
}
