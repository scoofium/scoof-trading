#include "sim/backtest/TradeStats.h"

#include <algorithm>
#include <chrono>
#include <cstdint>

#include "model/domain/Money.h"
#include "tools/decimal/FixedDouble.h"

namespace scoof::sim {
    TradeStats trade_stats(const std::span<const RoundTrip> trades) {
        TradeStats stats;
        std::int64_t held = 0;
        for (const RoundTrip& trade: trades) {
            if (trade.open) {
                ++stats.open;
                continue;
            }
            const double net = trade.net() ? to_double(*trade.net()) : to_double(trade.profit) - to_double(trade.commission);
            stats.best = stats.closed == 0 ? net : std::max(stats.best, net);
            stats.worst = stats.closed == 0 ? net : std::min(stats.worst, net);
            ++stats.closed;
            stats.net += net;
            stats.commissions += to_double(trade.commission);
            held += trade.duration().count();
            if (net > 0.0) {
                ++stats.won;
                stats.won_total += net;
            } else if (net < 0.0) {
                ++stats.lost;
                stats.lost_total -= net;
            }
        }
        if (stats.closed != 0) {
            stats.held = std::chrono::milliseconds(held / static_cast<std::int64_t>(stats.closed));
        }
        return stats;
    }
}
