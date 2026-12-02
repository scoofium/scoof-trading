#pragma once

#include <vector>

#include "adapter/binance/protocol/msg/HistoricalKline.h"

namespace scoof::binance {
    // GET /fapi/v1/klines: oldest first.
    struct KlineHistory final {
        std::vector<HistoricalKline> klines;
    };
}
