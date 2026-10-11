#include <benchmark/benchmark.h>

#include <cstddef>
#include <cstdint>
#include <random>
#include <vector>

#include "model/domain/Money.h"
#include "model/domain/Price.h"
#include "model/domain/Quantity.h"
#include "tools/decimal/Fixed.h"

// Price, Quantity and Money are meant to cost nothing over the integers they hold: each
// benchmark runs the same loop over raw integers, over Fixed, and over the domain types.

namespace {
    using scoof::Fixed;
    using scoof::Money;
    using scoof::Price;
    using scoof::Quantity;

    constexpr std::size_t COUNT = 4096;

    std::vector<std::int64_t> random_raws(const std::int64_t low, const std::int64_t high, const unsigned seed) {
        std::mt19937_64 rng(seed);
        std::uniform_int_distribution<std::int64_t> dist(low, high);
        std::vector<std::int64_t> raws(COUNT);
        for (auto& raw: raws) {
            raw = dist(rng);
        }
        return raws;
    }

    // BTCUSDT-like prices at precision 2 and sizes at precision 8.
    const std::vector<std::int64_t> PRICES = random_raws(6'000'000, 7'000'000, 1);
    const std::vector<std::int64_t> SIZES = random_raws(100'000, 10'000'000, 2);

    void count_items(benchmark::State& state) {
        state.SetItemsProcessed(static_cast<std::int64_t>(state.iterations() * COUNT));
    }

    template<typename T, typename Make>
    std::vector<T> make(const std::vector<std::int64_t>& raws, Make make_one) {
        std::vector<T> values;
        values.reserve(raws.size());
        for (const auto raw: raws) {
            values.push_back(make_one(raw));
        }
        return values;
    }

    // spread[i] = ask[i] - bid[i]

    void BM_Spread_Raw(benchmark::State& state) {
        const auto& p = PRICES;
        std::vector<std::int64_t> out(COUNT);
        for (auto _: state) {
            for (std::size_t i = 0; i < COUNT; ++i) {
                out[i] = p[COUNT - 1 - i] - p[i];
            }
            benchmark::DoNotOptimize(out.data());
            benchmark::ClobberMemory();
        }
        count_items(state);
    }
    BENCHMARK(BM_Spread_Raw);

    template<std::uint8_t P>
    void BM_Spread_Price(benchmark::State& state) {
        const auto p = make<Price<P>>(PRICES, [](const std::int64_t raw) { return Price<P>(raw, 2); });
        std::vector<Price<P>> out(COUNT, Price<P>(0, 2));
        for (auto _: state) {
            for (std::size_t i = 0; i < COUNT; ++i) {
                out[i] = p[COUNT - 1 - i] - p[i];
            }
            benchmark::DoNotOptimize(out.data());
            benchmark::ClobberMemory();
        }
        count_items(state);
    }
    BENCHMARK(BM_Spread_Price<2>)->Name("BM_Spread_Price<2>");
    BENCHMARK(BM_Spread_Price<scoof::DYNAMIC_PRECISION>)->Name("BM_Spread_Price<>");

    // notional[i] = price[i] * size[i]

    void BM_Notional_Raw(benchmark::State& state) {
        const auto& p = PRICES;
        const auto& q = SIZES;
        std::vector<std::int64_t> out(COUNT);
        for (auto _: state) {
            for (std::size_t i = 0; i < COUNT; ++i) {
                out[i] = p[i] * q[i];
            }
            benchmark::DoNotOptimize(out.data());
            benchmark::ClobberMemory();
        }
        count_items(state);
    }
    BENCHMARK(BM_Notional_Raw);

    void BM_Notional_Fixed(benchmark::State& state) {
        const auto p = make<Fixed<2>>(PRICES, [](const std::int64_t raw) { return Fixed<2>(static_cast<std::uint64_t>(raw), 2); });
        const auto q = make<Fixed<8>>(SIZES, [](const std::int64_t raw) { return Fixed<8>(static_cast<std::uint64_t>(raw), 8); });
        std::vector<Fixed<10>> out(COUNT, Fixed<10>(0, 10));
        for (auto _: state) {
            for (std::size_t i = 0; i < COUNT; ++i) {
                out[i] = p[i] * q[i];
            }
            benchmark::DoNotOptimize(out.data());
            benchmark::ClobberMemory();
        }
        count_items(state);
    }
    BENCHMARK(BM_Notional_Fixed);

    template<std::uint8_t P, std::uint8_t Q>
    void BM_Notional_PriceTimesQuantity(benchmark::State& state) {
        const auto p = make<Price<P>>(PRICES, [](const std::int64_t raw) { return Price<P>(raw, 2); });
        const auto q = make<Quantity<Q>>(SIZES, [](const std::int64_t raw) { return Quantity<Q>(static_cast<std::uint64_t>(raw), 8); });
        using Result = decltype(p[0] * q[0]);
        std::vector<Result> out(COUNT, Result(0, 10));
        for (auto _: state) {
            for (std::size_t i = 0; i < COUNT; ++i) {
                out[i] = p[i] * q[i];
            }
            benchmark::DoNotOptimize(out.data());
            benchmark::ClobberMemory();
        }
        count_items(state);
    }
    BENCHMARK(BM_Notional_PriceTimesQuantity<2, 8>)->Name("BM_Notional_Price<2>*Quantity<8>");
    BENCHMARK(BM_Notional_PriceTimesQuantity<scoof::DYNAMIC_PRECISION, scoof::DYNAMIC_PRECISION>)->Name("BM_Notional_Price<>*Quantity<>");

    // mid[i] = (bid[i] + ask[i]) / 2, rounded half away from zero.

    template<std::uint8_t P>
    void BM_Mid_Price(benchmark::State& state) {
        const auto p = make<Price<P>>(PRICES, [](const std::int64_t raw) { return Price<P>(raw, 2); });
        std::vector<Price<P>> out(COUNT, Price<P>(0, 2));
        for (auto _: state) {
            for (std::size_t i = 0; i < COUNT; ++i) {
                out[i] = (p[i] + p[COUNT - 1 - i]) / 2;
            }
            benchmark::DoNotOptimize(out.data());
            benchmark::ClobberMemory();
        }
        count_items(state);
    }
    BENCHMARK(BM_Mid_Price<2>)->Name("BM_Mid_Price<2>");

    void BM_Mid_Fixed(benchmark::State& state) {
        const auto p = make<Fixed<2>>(PRICES, [](const std::int64_t raw) { return Fixed<2>(static_cast<std::uint64_t>(raw), 2); });
        std::vector<Fixed<2>> out(COUNT, Fixed<2>(0, 2));
        for (auto _: state) {
            for (std::size_t i = 0; i < COUNT; ++i) {
                out[i] = (p[i] + p[COUNT - 1 - i]) / 2;
            }
            benchmark::DoNotOptimize(out.data());
            benchmark::ClobberMemory();
        }
        count_items(state);
    }
    BENCHMARK(BM_Mid_Fixed);
}
