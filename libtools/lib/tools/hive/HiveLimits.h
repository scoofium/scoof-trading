#pragma once

#include <cstddef>

namespace scoof {
    /// Minimum and maximum element capacity of a Hive block, as std::hive_limits.
    struct HiveLimits {
        std::size_t min;
        std::size_t max;

        constexpr HiveLimits(const std::size_t minimum, const std::size_t maximum) noexcept:
            min(minimum),
            max(maximum) {}
    };
}
