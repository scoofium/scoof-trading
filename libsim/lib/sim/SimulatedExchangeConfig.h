#pragma once

#include <chrono>
#include <unordered_map>
#include <vector>

#include "domain/InstrumentId.h"
#include "sim/Deposit.h"
#include "sim/Fees.h"
#include "sim/OrderMatcher.h"

namespace scoof::sim {
    struct SimulatedExchangeConfig final {
        // From when a command is sent to when the venue acts on it; the venue answers at once.
        std::chrono::milliseconds latency{0};
        MatchingOptions matching{};
        Fees fees{};                                       // of each instrument not in instrument_fees
        std::unordered_map<InstrumentId, Fees> instrument_fees{}; // in place of `fees`
        std::vector<Deposit> deposits{};
    };
}
