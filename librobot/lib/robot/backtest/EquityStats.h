#pragma once

#include <cstddef>
#include <span>
#include <string>
#include <vector>

#include "model/domain/Money.h"
#include "sim/backtest/EquityPoint.h"

namespace scoof::robot {
    // What an account's equity curve in one currency came to.
    struct EquityStats final {
        std::string currency;
        Money<> first;        // where it started
        Money<> last;         // where it ended
        Money<> low;
        Money<> high;
        Money<> max_drawdown; // the largest fall from a high it had before: open losses count
        std::size_t points = 0;
    };

    // Of each currency of `curve`, in the order first met.
    [[nodiscard]]
    std::vector<EquityStats> equity_stats(std::span<const sim::EquityPoint> curve);
}
