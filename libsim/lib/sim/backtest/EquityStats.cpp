#include "sim/backtest/EquityStats.h"

#include <algorithm>

namespace scoof::sim {
    std::vector<EquityStats> equity_stats(const std::span<const EquityPoint> curve) {
        std::vector<EquityStats> out;
        for (const EquityPoint& point: curve) {
            auto stats = std::ranges::find(out, point.currency, &EquityStats::currency);
            if (stats == out.end()) {
                out.push_back(EquityStats{.currency = point.currency,
                                          .first = point.equity,
                                          .last = point.equity,
                                          .low = point.equity,
                                          .high = point.equity,
                                          .max_drawdown = point.equity - point.equity,
                                          .points = 1});
                continue;
            }
            stats->last = point.equity;
            stats->low = std::min(stats->low, point.equity);
            // The high so far is the peak a fall is measured from.
            stats->high = std::max(stats->high, point.equity);
            stats->max_drawdown = std::max(stats->max_drawdown, stats->high - point.equity);
            ++stats->points;
        }
        return out;
    }
}
