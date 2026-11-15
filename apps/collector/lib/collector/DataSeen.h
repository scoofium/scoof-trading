#pragma once

#include <chrono>
#include <cstdint>
#include <optional>

namespace scoof::collector {
    // What a MarketCollector has been given of one kind of an instrument's data: how much, and
    // when the last item was received (its ts_local), so that a stream that went quiet is seen.
    struct DataSeen final {
        std::uint64_t items = 0;
        std::optional<std::chrono::milliseconds> last{}; // none before the first
    };
}
