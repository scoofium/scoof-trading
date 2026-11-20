#pragma once

#include <chrono>

namespace scoof::robot {
    struct QuestWriterConfig final {
        // How often every position known is written, valued at the market, besides each time a
        // fill or the venue moves it; never if zero.
        std::chrono::milliseconds positions_every = std::chrono::seconds(5);
    };
}
