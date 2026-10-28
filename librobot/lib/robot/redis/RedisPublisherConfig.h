#pragma once

#include <chrono>
#include <cstddef>
#include <string>
#include <utility>
#include <vector>

namespace scoof::robot {
    // What a RedisPublisher writes where, and how much it lets wait.
    struct RedisPublisherConfig final {
        // Every key starts with it and a ':', so that robots sharing a Redis keep apart: name
        // each robot's.
        std::string prefix = "scoof";
        // How often the positions and the equity are written. Fills go out as they come.
        std::chrono::milliseconds every{1000};
        // About how many entries each stream keeps (XADD's MAXLEN ~): the oldest go first.
        std::size_t max_len = 100'000;
        // Requests sent and not yet answered. Past it, what would be sent is dropped and
        // counted, rather than queued for a server that does not keep up, or is not there.
        std::size_t max_pending = 16;
        // What the run is, names and values, written to `<prefix>:meta` at once and each minute:
        // the strategy, its parameters, where it trades, since when. None if empty.
        std::vector<std::pair<std::string, std::string>> meta{};
    };
}
