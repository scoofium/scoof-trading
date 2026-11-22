#pragma once

#include <chrono>

namespace scoof::robot {
    struct TsdbWriterConfig final {
        // How often every position known is written, valued at the market, besides each time a
        // fill or the venue moves it; never if zero.
        std::chrono::milliseconds positions_every = std::chrono::seconds(5);
        // Whether the market data the strategies take is written too: trades, quotes, bars,
        // funding rates, liquidations and books. Off, only the robot's own orders, fills and
        // positions are, for robots that share a server with a collector that records the
        // market once for all of them.
        bool market = true;
    };
}
