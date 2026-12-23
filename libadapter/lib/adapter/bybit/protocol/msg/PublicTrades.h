#pragma once

#include <vector>

#include "adapter/bybit/protocol/msg/PublicTrade.h"

namespace scoof::bybit {
    // A push of topic "publicTrade.<symbol>", oldest trade first.
    struct PublicTrades final {
        std::vector<PublicTrade> trades;
    };
}
