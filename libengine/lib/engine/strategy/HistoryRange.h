#pragma once

#include <chrono>
#include <cstddef>
#include <optional>

namespace scoof {
    // Which past data a Strategy asks for: what falls from `start` to `end`, both included, and
    // of that the newest `limit`.
    struct HistoryRange final {
        std::optional<std::chrono::milliseconds> start{};
        std::optional<std::chrono::milliseconds> end{};
        std::optional<std::size_t> limit{};
    };
}
