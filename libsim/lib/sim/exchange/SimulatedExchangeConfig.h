#pragma once

#include <chrono>
#include <unordered_map>
#include <vector>

#include "model/domain/InstrumentId.h"
#include "sim/exchange/Deposit.h"
#include "sim/exchange/Fees.h"
#include "sim/matching/MatchingOptions.h"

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
