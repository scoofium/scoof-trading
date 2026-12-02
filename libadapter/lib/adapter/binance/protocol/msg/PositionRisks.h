#pragma once

#include <vector>

#include "adapter/binance/protocol/msg/PositionRisk.h"

namespace scoof::binance {
    // GET /fapi/v3/positionRisk.
    struct PositionRisks final {
        std::vector<PositionRisk> positions;
    };
}
