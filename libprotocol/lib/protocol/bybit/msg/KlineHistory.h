#pragma once

#include <string>
#include <vector>

#include "protocol/bybit/enums/Category.h"
#include "protocol/bybit/msg/HistoricalKline.h"

namespace scoof::bybit {
    // The klines of one symbol, newest first, as Bybit lists them; the first may still be open.
    struct KlineHistory final {
        Category category = Category::Linear;
        std::string symbol;
        std::vector<HistoricalKline> klines;
    };
}
