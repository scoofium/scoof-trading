#pragma once

#include <vector>

#include "adapter/bybit/protocol/msg/HistoricalKline.h"

namespace scoof::bybit {
    // The klines of one symbol, newest first, as Bybit lists them; the first may still be open.
    struct KlineHistory final {
        std::vector<HistoricalKline> klines;
    };
}
