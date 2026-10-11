#pragma once

#include <functional>
#include <map>
#include <string>

#include "model/domain/Money.h"
#include "sim/exchange/SimulatedExchange.h"

namespace scoof::sim {
    // What one venue's account came to.
    struct VenueResult final {
        std::string venue;
        std::map<std::string, Money<>, std::less<>> balances;      // at the end, per currency
        std::map<std::string, Money<>, std::less<>> max_drawdowns; // per currency
        SimulatedExchangeStats stats;
    };
}
