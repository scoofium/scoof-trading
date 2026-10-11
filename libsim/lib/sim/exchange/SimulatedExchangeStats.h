#pragma once

#include <cstdint>

namespace scoof::sim {
    // What a simulated venue has done, for monitoring.
    struct SimulatedExchangeStats final {
        std::uint64_t orders = 0;            // submits it acted on
        std::uint64_t rejected = 0;          // of those
        std::uint64_t fills = 0;
        std::uint64_t fills_refused = 0;     // fills its account could not hold, their orders canceled
        std::uint64_t modifies_refused = 0;  // modifies it kept the order's terms through
        std::uint64_t cancels_too_late = 0;  // of orders no longer working
    };
}
