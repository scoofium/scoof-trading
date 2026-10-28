#pragma once

#include <chrono>
#include <string>

#include "model/domain/Money.h"

namespace scoof::sim {
    // A balance as it stood after a change: a deposit, a fill's profit, or what a fill of a
    // pair paid or was paid, its commission, or funding.
    struct BalanceChange final {
        std::chrono::milliseconds ts{};
        std::string currency;
        Money<> balance;
        // The balance as if the pairs' positions were still the cash they cost: what they cost
        // added to their quote currency's, what they hold taken from their base currency's. A
        // buy of a pair moves neither; its commission, and what a sale makes, do.
        Money<> at_cost;
    };
}
