#pragma once

#include <cstdint>

namespace scoof::adapter {
    // What a venue's execution client has sent and heard back, for monitoring.
    struct ExecutionClientStats final {
        std::uint64_t submits = 0;   // sent to the venue
        std::uint64_t modifies = 0;  // sent to the venue
        std::uint64_t cancels = 0;   // sent to the venue
        std::uint64_t invalid = 0;   // requests not sent, as the venue could not take them
        std::uint64_t refused = 0;   // by the venue
        std::uint64_t unknown = 0;   // outcomes
        std::uint64_t look_ups = 0;  // of orders whose outcome was unknown
        std::uint64_t unhandled = 0; // events and positions the engine did not take, or with no engine
        std::uint64_t forgotten = 0; // closed orders, at the last reset()
    };
}
