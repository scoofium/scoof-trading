#pragma once

#include <chrono>
#include <cstddef>
#include <string>
#include <utility>
#include <vector>

namespace scoof::collector {
    // What a CollectorPublisher writes where, how often, and how much it lets wait.
    struct CollectorPublisherConfig final {
        // Every key starts with it and a ':', so that collectors sharing a Redis keep apart: name
        // each one's, as the robots' are named.
        std::string prefix = "collector";
        // How often everything is written.
        std::chrono::milliseconds every{5000};
        // How long the heartbeat outlives its last writing: past it, the collector is gone, or
        // cannot reach Redis. Three writings by default, so that one late is no alarm.
        std::chrono::milliseconds heartbeat_ttl{15000};
        // How long quotes and order books may go without an item before they are stale: they
        // come many times a second while a stream is up. Trades and funding rates are never
        // called stale, as a quiet market has none for minutes.
        std::chrono::milliseconds stale_after{60000};
        // About how many entries the counters' stream keeps (XADD's MAXLEN ~).
        std::size_t max_len = 100'000;
        // Requests sent and not yet answered: past it, what would be sent is dropped and
        // counted, rather than queued for a server that does not keep up, or is not there.
        std::size_t max_pending = 4;
        // What the recording is, names and values, in the heartbeat: the venue, the
        // instruments, where the files go.
        std::vector<std::pair<std::string, std::string>> meta{};
    };
}
