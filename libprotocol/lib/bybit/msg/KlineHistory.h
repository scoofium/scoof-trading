#pragma once

#include <chrono>
#include <string>
#include <vector>

#include "bybit/enums/Category.h"
#include "common/DecimalText.h"

namespace scoof::bybit {
    // A kline from GET /v5/market/kline: the bar that started at `start`, closed or still open.
    struct HistoricalKline final {
        std::chrono::milliseconds start{};
        protocol::Decimal open{0, 0};
        protocol::Decimal high{0, 0};
        protocol::Decimal low{0, 0};
        protocol::Decimal close{0, 0};
        protocol::Decimal volume{0, 0};   // in the base coin, or contracts for inverse
        protocol::Decimal turnover{0, 0}; // in the quote coin, or the base coin for inverse
    };

    // The klines of one symbol, newest first, as Bybit lists them; the first may still be open.
    struct KlineHistory final {
        Category category = Category::Linear;
        std::string symbol;
        std::vector<HistoricalKline> klines;
    };
}
