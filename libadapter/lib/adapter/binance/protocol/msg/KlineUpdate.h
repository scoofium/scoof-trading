#pragma once

#include <string>

#include "adapter/binance/protocol/msg/Kline.h"

namespace scoof::binance {
    // A push of "<symbol>@kline_<interval>": the kline as it stands, every 250 ms while it
    // changes, and once more as it closes.
    struct KlineUpdate final {
        std::string symbol;
        Kline kline;
    };
}
