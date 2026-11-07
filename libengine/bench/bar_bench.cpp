#include <benchmark/benchmark.h>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <random>
#include <vector>

#include "engine/aggregator/BarAggregatorFactory.h"
#include "model/tick/QuoteTick.h"
#include "model/tick/TradeTick.h"

// The cost of one update through each bar aggregator: trades, or quotes for the mid, arriving
// 10 ms apart with BTCUSDT-like prices and sizes, so that bars close as they would live. Each
// pass over the updates takes a new aggregator: the same updates again would be late for a
// time aggregator, which ignores them.

namespace {
    using namespace std::chrono_literals;

    constexpr std::size_t COUNT = 4096;
    constexpr std::uint8_t PRICE_PRECISION = 2;
    constexpr std::uint8_t SIZE_PRECISION = 3;
    const scoof::InstrumentId BTCUSDT = *scoof::InstrumentId::from("BTCUSDT-PERP.BINANCE");

    std::vector<scoof::TradeTick> trades() {
        std::mt19937_64 rng(1);
        std::uniform_int_distribution<std::int64_t> price(6'500'000, 6'510'000);
        std::uniform_int_distribution<std::uint64_t> size(1, 2'000);
        std::vector<scoof::TradeTick> result;
        result.reserve(COUNT);
        for (std::size_t i = 0; i < COUNT; ++i) {
            const auto ts = std::chrono::milliseconds(10 * static_cast<std::int64_t>(i));
            result.push_back(*scoof::TradeTick::from(BTCUSDT, scoof::Price<>(price(rng), PRICE_PRECISION), scoof::Quantity<>(size(rng), SIZE_PRECISION),
                                                     scoof::AggressorSide::Buyer, "1", ts, ts));
        }
        return result;
    }

    void run_trades(benchmark::State& state, const std::string_view spec) {
        const auto updates = trades();
        std::size_t bars = 0;
        const scoof::BarType bar_type(BTCUSDT, *scoof::BarSpecification::from(spec), scoof::AggregationSource::Internal);
        for (auto _: state) {
            state.PauseTiming();
            const auto aggregator = scoof::make_bar_aggregator(bar_type, PRICE_PRECISION, SIZE_PRECISION, [&bars](const scoof::Bar&) { ++bars; });
            state.ResumeTiming();
            for (const auto& trade: updates) {
                aggregator->handle_trade(trade);
            }
            benchmark::DoNotOptimize(bars);
        }
        state.SetItemsProcessed(static_cast<std::int64_t>(state.iterations() * COUNT));
        state.counters["updates/bar"] = benchmark::Counter(static_cast<double>(state.iterations() * COUNT) / static_cast<double>(bars == 0 ? 1 : bars));
    }

    void BM_Tick(benchmark::State& state) { run_trades(state, "100-TICK-LAST"); }
    void BM_Volume(benchmark::State& state) { run_trades(state, "10-VOLUME-LAST"); }
    void BM_Value(benchmark::State& state) { run_trades(state, "1000000-VALUE-LAST"); }
    void BM_Time(benchmark::State& state) { run_trades(state, "1-SECOND-LAST"); }
    BENCHMARK(BM_Tick);
    BENCHMARK(BM_Volume);
    BENCHMARK(BM_Value);
    BENCHMARK(BM_Time);

    void BM_TimeFromQuoteMid(benchmark::State& state) {
        std::vector<scoof::QuoteTick> updates;
        for (const auto& trade: trades()) {
            updates.push_back(scoof::QuoteTick::from(BTCUSDT, trade.price(), scoof::Price<>(trade.price().raw() + 1, PRICE_PRECISION), trade.size(), trade.size(), trade.ts_venue(), trade.ts_local()).value());
        }
        std::size_t bars = 0;
        const scoof::BarType bar_type(BTCUSDT, *scoof::BarSpecification::from("1-SECOND-MID"), scoof::AggregationSource::Internal);
        for (auto _: state) {
            state.PauseTiming();
            const auto aggregator = scoof::make_bar_aggregator(bar_type, PRICE_PRECISION, SIZE_PRECISION, [&bars](const scoof::Bar&) { ++bars; });
            state.ResumeTiming();
            for (const auto& quote: updates) {
                aggregator->handle_quote(quote);
            }
            benchmark::DoNotOptimize(bars);
        }
        state.SetItemsProcessed(static_cast<std::int64_t>(state.iterations() * COUNT));
        state.counters["updates/bar"] = benchmark::Counter(static_cast<double>(state.iterations() * COUNT) / static_cast<double>(bars == 0 ? 1 : bars));
    }
    BENCHMARK(BM_TimeFromQuoteMid);
}
