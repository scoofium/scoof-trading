#pragma once

#include <chrono>

#include "adapter/bybit/protocol/enums/KlineInterval.h"
#include "tools/protocol/DecimalText.h"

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
}
