#pragma once

#include <cstdint>

namespace scoof::sim {
    // What a simulated venue has done, for monitoring.
    struct SimulatedExchangeStats final {
        std::uint64_t orders = 0;            // submits it acted on
        std::uint64_t rejected = 0;          // of those
        std::uint64_t fills = 0;
        std::uint64_t fills_refused = 0;     // fills its account could not hold, their orders canceled
        std::uint64_t modifies_refused = 0;  // modifies it kept the order's terms through
        std::uint64_t cancels_too_late = 0;  // of orders no longer working
        std::uint64_t funding_payments = 0;  // funding charged to, or paid to, an open position
        std::uint64_t funding_unpriced = 0;  // funding times an open position passed uncharged: no price to value it at, or too large to count
        std::uint64_t deposits_refused = 0;  // deposits too large for their currency's balance to hold, left out
        std::uint64_t balances_untaken = 0;  // reports of the balances the engine could not take all of, as with no price to seed a pair's position at
    };
}
