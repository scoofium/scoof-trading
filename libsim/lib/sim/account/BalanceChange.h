#pragma once

#include <chrono>
#include <string>

#include "model/domain/Money.h"

namespace scoof::sim {
    // A balance as it stood after a change: a deposit, a fill's profit, or its commission.
    struct BalanceChange final {
        std::chrono::milliseconds ts{};
        std::string currency;
        Money<> balance;
    };
}
