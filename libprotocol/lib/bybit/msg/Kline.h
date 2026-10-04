#pragma once

#include <chrono>
#include <string>
#include <vector>

#include "bybit/enums/KlineInterval.h"
#include "common/DecimalText.h"

namespace scoof::bybit {
    struct Kline final {
        std::chrono::milliseconds start{};
        std::chrono::milliseconds end{};
        KlineInterval interval = KlineInterval::Minute1;
        protocol::Decimal open{0, 0};
        protocol::Decimal close{0, 0};
        protocol::Decimal high{0, 0};
        protocol::Decimal low{0, 0};
        protocol::Decimal volume{0, 0};
        protocol::Decimal turnover{0, 0};
        bool confirm = false; // whether the candle has closed
        std::chrono::milliseconds timestamp{};
    };

    // A push of topic "kline.<interval>.<symbol>".
    struct KlineUpdate final {
        std::string symbol;
        KlineInterval interval = KlineInterval::Minute1;
        std::chrono::milliseconds ts{};
        std::vector<Kline> klines;
    };
}
