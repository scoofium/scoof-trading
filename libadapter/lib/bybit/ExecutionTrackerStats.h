#pragma once

#include <cstdint>

namespace scoof::adapter::bybit {
    // What ExecutionTracker has seen, for monitoring: what it could not use is counted, not reported.
    struct ExecutionTrackerStats final {
        std::uint64_t orders = 0;            // order updates
        std::uint64_t executions = 0;
        std::uint64_t positions = 0;         // position updates
        std::uint64_t not_trades = 0;        // executions paying funding or settling, which move nothing here
        std::uint64_t skipped = 0;           // of an instrument not loaded, or that the model cannot hold, see ExecutionSkip
        std::uint64_t refused = 0;           // events an Order or Position refused, as out of turn
        std::uint64_t position_mismatches = 0; // Bybit's positions that differ from those its fills made
    };
}
