#pragma once

#include <chrono>
#include <vector>

#include "adapter/bybit/protocol/msg/PublicTrade.h"

namespace scoof::bybit {
    // A push of topic "publicTrade.<symbol>", oldest trade first.
    struct PublicTrades final {
        std::chrono::milliseconds ts{};
        std::vector<PublicTrade> trades;
    };
}
