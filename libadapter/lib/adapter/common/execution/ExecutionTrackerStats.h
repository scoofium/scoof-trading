#pragma once

#include <cstdint>

namespace scoof::adapter {
    // What a venue's execution tracker has seen, for monitoring: what it could not use is counted,
    // not reported.
    struct ExecutionTrackerStats final {
        std::uint64_t orders = 0;            // order updates
        std::uint64_t executions = 0;        // fills, and the venue's other executions
        std::uint64_t positions = 0;         // position updates
        std::uint64_t not_trades = 0;        // executions settling or delivering a contract, which move nothing here
        std::uint64_t funding_payments = 0;  // funding the venue charged or paid a position
        std::uint64_t skipped = 0;           // of an instrument not loaded, or that the model cannot hold
        std::uint64_t refused = 0;           // events an Order or Position refused, as out of turn
        std::uint64_t position_mismatches = 0; // the venue's positions that differ from those its fills made
    };
}
