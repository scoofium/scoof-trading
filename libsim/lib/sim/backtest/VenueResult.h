#pragma once

#include <functional>
#include <map>
#include <string>
#include <vector>

#include "model/domain/Money.h"
#include "sim/backtest/EquityPoint.h"
#include "sim/exchange/SimulatedExchange.h"

namespace scoof::sim {
    // What one venue's account came to.
    struct VenueResult final {
        std::string venue;
        std::map<std::string, Money<>, std::less<>> balances;      // at the end, per currency
        std::map<std::string, Money<>, std::less<>> max_drawdowns; // per currency, of the balance
        std::map<std::string, Money<>, std::less<>> funding;       // received, net, per currency paid in
        // What the account was worth over time, per currency held: at the start, after each
        // fill, at each funding charge, every BacktestConfig::equity_every, and at the end; in
        // time order.
        std::vector<EquityPoint> equity;
        SimulatedExchangeStats stats;
    };
}
