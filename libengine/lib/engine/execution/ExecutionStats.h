#pragma once

#include <cstdint>

namespace scoof {
    // What the execution engine has seen, for monitoring.
    struct ExecutionStats final {
        std::uint64_t orders = 0;              // submitted
        std::uint64_t events = 0;              // of orders, taken or refused
        std::uint64_t refused = 0;             // events an order or position refused, as out of turn
        std::uint64_t unknown = 0;             // events of no order known here: placed elsewhere
        std::uint64_t untracked = 0;           // fills and positions of an instrument not loaded, and balances that tell no pair's position
        std::uint64_t position_mismatches = 0; // the venue's positions, or pairs' balances, that differ from those the fills made
        std::uint64_t funding_payments = 0;    // funding the venue charged or paid a position held here
    };
}
