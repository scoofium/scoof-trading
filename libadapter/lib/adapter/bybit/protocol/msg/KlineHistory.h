#pragma once

#include <string>
#include <vector>

#include "adapter/bybit/protocol/enums/Category.h"
#include "adapter/bybit/protocol/msg/HistoricalKline.h"

namespace scoof::bybit {
    // The klines of one symbol, newest first, as Bybit lists them; the first may still be open.
    struct KlineHistory final {
        Category category = Category::Linear;
        std::string symbol;
        std::vector<HistoricalKline> klines;
    };
}
