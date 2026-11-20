#pragma once

#include <string>
#include <vector>

#include "adapter/okx/protocol/msg/Candle.h"
#include "adapter/okx/protocol/msg/ChannelArg.h"

namespace scoof::okx {
    // A push of channel "candle<bar>", e.g. "candle1m" or "candle1Dutc", on the business stream.
    struct CandleUpdate final {
        ChannelArg arg{};
        std::string bar{}; // the channel's bar, e.g. "1m", "1H", "1Dutc"
        std::vector<Candle> data{};
    };
}
