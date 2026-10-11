#pragma once

#include <chrono>
#include <cstddef>

namespace scoof {
    // At most `count` commands in any `interval`.
    struct RateLimit final {
        std::size_t count = 0;
        std::chrono::milliseconds interval{};
    };
}
