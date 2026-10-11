#pragma once

#include <chrono>
#include <cstddef>
#include <optional>
#include <span>

#include "sim/backtest/RoundTrip.h"

namespace scoof::robot {
    // What a backtest's round trips came to, counted on those that closed, each by its profit
    // less its commissions. In doubles: these are for reading and comparing, not for accounts.
    struct TradeStats final {
        std::size_t closed = 0;
        std::size_t open = 0;      // left open at the end, and not counted below
        std::size_t won = 0;       // made money
        std::size_t lost = 0;      // lost it; the rest came to nothing
        double net = 0.0;          // of all that closed
        double won_total = 0.0;    // of those that won
        double lost_total = 0.0;   // of those that lost, as a loss: not below zero
        double best = 0.0;
        double worst = 0.0;
        double commissions = 0.0;
        std::chrono::milliseconds held{}; // the average time from open to close

        // The share that won, 0 to 1; zero when none closed.
        [[nodiscard]]
        double win_rate() const noexcept {
            return closed != 0 ? static_cast<double>(won) / static_cast<double>(closed) : 0.0;
        }

        [[nodiscard]]
        double average_win() const noexcept {
            return won != 0 ? won_total / static_cast<double>(won) : 0.0;
        }

        [[nodiscard]]
        double average_loss() const noexcept {
            return lost != 0 ? lost_total / static_cast<double>(lost) : 0.0;
        }

        // What the winners made for each unit the losers lost; nothing when nothing was lost.
        [[nodiscard]]
        std::optional<double> profit_factor() const noexcept {
            return lost_total > 0.0 ? std::optional(won_total / lost_total) : std::nullopt;
        }
    };

    [[nodiscard]]
    TradeStats trade_stats(std::span<const sim::RoundTrip> trades);
}
