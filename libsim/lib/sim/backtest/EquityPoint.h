#pragma once

#include <chrono>
#include <string>

#include "model/domain/Money.h"

namespace scoof::sim {
    // What a simulated account was worth in one currency at one time: a point of its equity
    // curve.
    struct EquityPoint final {
        std::chrono::milliseconds ts{};
        std::string currency;
        Money<> balance; // what was settled: deposits, profits taken, commissions paid
        Money<> equity;  // the balance and what the open positions would make closed then
    };
}
