#pragma once

#include <chrono>
#include <string>
#include <vector>

#include "adapter/bybit/protocol/enums/KlineInterval.h"
#include "adapter/bybit/protocol/msg/Kline.h"

namespace scoof::bybit {
    // A push of topic "kline.<interval>.<symbol>".
    struct KlineUpdate final {
        std::string symbol;
        KlineInterval interval = KlineInterval::Minute1;
        std::chrono::milliseconds ts{};
        std::vector<Kline> klines;
    };
}
