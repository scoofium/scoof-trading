#pragma once

// A synthetic market for scan_absorption: what it is to find, planted, so that the scan is seen
// to find it before there is a recording to run it on.

#include <chrono>
#include <cstdint>
#include <random>
#include <string>
#include <variant>
#include <vector>

#include "model/domain/InstrumentId.h"
#include "model/domain/Price.h"
#include "model/domain/Quantity.h"
#include "model/liquidation/Liquidation.h"
#include "model/position/PositionSide.h"
#include "model/tick/AggressorSide.h"
#include "model/tick/QuoteTick.h"
#include "model/tick/TradeTick.h"

namespace scoof::store::examples {
    // What the synthetic market is made of, and what is planted in it.
    struct SyntheticFlowConfig final {
        std::uint32_t seed = 1;
        // From midnight of 2026-10-07, UTC, as the recordings of data/.
        std::chrono::sys_days start{std::chrono::year(2026) / 10 / 7};
        std::chrono::hours length{6};
        // Every `every`, one side of the book absorbs aggressive flow for `episode`: it does not
        // move while three trades a second of 1.5 hit it, showing 5. In half the episodes the
        // flow against it starts with three liquidations of the other side's positions, of a
        // longs at the bid, shorts at the ask: those are followed for `drift_for` by a move
        // the absorbing side's way of `drift_ticks` in all. The rest by none: just noise.
        std::chrono::seconds every{180};
        std::chrono::seconds episode{10};
        std::chrono::seconds drift_for{60};
        double drift_ticks = 9.0;
    };

    // Prices in cents around 100.00, a cent apart, sizes in thousandths: of `instrument`, with
    // those precisions. A quote each second, a tick's spread; between episodes the mid takes a
    // random step half of the seconds, and trades of 0.5 come at either side, so that levels
    // move too often to absorb.
    template<typename... Ts>
    std::vector<std::variant<Ts...>> synthetic_flow(const InstrumentId& instrument, const SyntheticFlowConfig& config) {
        using namespace std::chrono_literals;
        std::mt19937 random(config.seed);
        std::bernoulli_distribution coin(0.5);
        std::vector<std::variant<Ts...>> out;
        std::int64_t bid = 10000; // in cents; the ask a cent above
        double drift = 0.0;       // ticks a second, while one lasts
        double carried = 0.0;     // of the drift, what is not yet a whole tick
        std::chrono::seconds drift_until{0};
        int trade_id = 0;
        bool at_bid = true;  // of the episode under way: which side holds
        bool forced = false; // and whether liquidations started its flow
        const auto quote = [&](const std::chrono::milliseconds time, const double bid_size, const double ask_size) {
            out.emplace_back(QuoteTick::from(instrument, Price<>(bid, 2), Price<>(bid + 1, 2), Quantity<>(static_cast<std::uint64_t>(bid_size * 1000), 3),
                                             Quantity<>(static_cast<std::uint64_t>(ask_size * 1000), 3), time, time)
                                 .value());
        };
        const auto trade = [&](const std::chrono::milliseconds time, const bool hit_bid, const std::uint64_t thousandths) {
            const auto aggressor = hit_bid ? AggressorSide::Seller : AggressorSide::Buyer;
            out.emplace_back(TradeTick::from(instrument, Price<>(hit_bid ? bid : bid + 1, 2), Quantity<>(thousandths, 3), aggressor, std::to_string(++trade_id),
                                             time, time)
                                 .value());
        };

        const auto length = std::chrono::duration_cast<std::chrono::seconds>(config.length);
        for (std::chrono::seconds second{0}; second < length; second += 1s) {
            const auto now = std::chrono::duration_cast<std::chrono::milliseconds>(config.start.time_since_epoch() + second);
            const auto into = second % config.every;
            if (second >= config.every && into < config.episode) {
                // An episode: one side holds, the flow hits it.
                if (into == 0s) {
                    at_bid = coin(random);
                    forced = coin(random);
                    if (forced) {
                        const auto side = at_bid ? PositionSide::Long : PositionSide::Short;
                        for (int i = 0; i < 3; ++i) {
                            const auto when = now + std::chrono::milliseconds(50 + 100 * i);
                            out.emplace_back(Liquidation::from(instrument, side, Price<>(at_bid ? bid - 20 : bid + 21, 2), Quantity<>(2000, 3), when, when).value());
                        }
                    }
                }
                quote(now, 5.0, 5.0);
                for (int i = 0; i < 3; ++i) {
                    trade(now + std::chrono::milliseconds(200 + 250 * i), at_bid, 1500);
                }
                if (into + 1s == config.episode) {
                    drift = forced ? (at_bid ? 1.0 : -1.0) * config.drift_ticks / static_cast<double>(config.drift_for.count()) : 0.0;
                    drift_until = second + 1s + config.drift_for;
                    carried = 0.0;
                }
                continue;
            }
            // Between episodes: a random step, the drift's share, and some trades.
            std::int64_t step = coin(random) ? (coin(random) ? 1 : -1) : 0;
            if (second < drift_until) {
                carried += drift;
                const auto whole = static_cast<std::int64_t>(carried);
                carried -= static_cast<double>(whole);
                step += whole;
            }
            bid += step;
            quote(now, 2.0, 2.0);
            trade(now + 500ms, coin(random), 500);
        }
        return out;
    }
}
