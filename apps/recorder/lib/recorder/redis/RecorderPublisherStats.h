#pragma once

#include <cstdint>

namespace scoof::recorder {
    // What a RecorderPublisher has sent, and what never got there.
    struct RecorderPublisherStats final {
        std::uint64_t sent = 0;    // requests handed to the client
        std::uint64_t failed = 0;  // of those, answered with no replies, or a command refused
        std::uint64_t dropped = 0; // not sent, as max_pending were waiting
    };
}
