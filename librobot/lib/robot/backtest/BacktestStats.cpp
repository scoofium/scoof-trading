#include <algorithm>
#include <cstdint>

#include "robot/backtest/EquityStats.h"
#include "robot/backtest/TradeStats.h"

namespace scoof::robot {
    namespace {
        double number(const Money<> value) noexcept {
            double out = static_cast<double>(value.raw());
            for (auto digits = value.precision(); digits > 0; --digits) {
                out /= 10.0;
            }
            return out;
        }
    }

    TradeStats trade_stats(const std::span<const sim::RoundTrip> trades) {
        TradeStats stats;
        std::int64_t held = 0;
        for (const sim::RoundTrip& trade: trades) {
            if (trade.open) {
                ++stats.open;
                continue;
            }
            const double net = trade.net() ? number(*trade.net()) : number(trade.profit) - number(trade.commission);
            stats.best = stats.closed == 0 ? net : std::max(stats.best, net);
            stats.worst = stats.closed == 0 ? net : std::min(stats.worst, net);
            ++stats.closed;
            stats.net += net;
            stats.commissions += number(trade.commission);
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

    std::vector<EquityStats> equity_stats(const std::span<const sim::EquityPoint> curve) {
        std::vector<EquityStats> out;
        for (const sim::EquityPoint& point: curve) {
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
