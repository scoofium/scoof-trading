#pragma once

#include <cstdint>

namespace scoof::adapter {
    // What a venue's PrivateFeed has seen, for monitoring. What its tracker could not use is
    // counted in the tracker's own stats.
    struct PrivateFeedStats final {
        std::uint64_t messages = 0;       // frames received
        std::uint64_t unreadable = 0;     // frames the parser could not read
        std::uint64_t logins = 0;         // logins the venue accepted
        std::uint64_t login_failures = 0; // logins the venue refused
        std::uint64_t rejected = 0;       // other requests the venue refused
        std::uint64_t disconnects = 0;    // connections ended or not made
        std::uint64_t order_events = 0;   // handed on
        std::uint64_t positions = 0;      // handed on
        std::uint64_t funding = 0;        // funding payments handed on
        std::uint64_t balances = 0;       // handed on
    };
}
