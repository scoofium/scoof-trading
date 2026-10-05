#pragma once

#include <chrono>
#include <cstddef>
#include <optional>

namespace scoof::adapter::bybit {
    // Which history MarketFeed fetches: what falls from `start` to `end`, both included, in
    // milliseconds since the epoch, and of that the newest `limit`.
    struct HistoryQuery final {
        std::optional<std::chrono::milliseconds> start{};
        std::optional<std::chrono::milliseconds> end{};
        std::optional<std::size_t> limit{};
    };
}
