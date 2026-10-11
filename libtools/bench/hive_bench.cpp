#include <benchmark/benchmark.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <list>
#include <random>
#include <variant>
#include <vector>

#include "tools/hive/Hive.h"
#include "tools/hive/MultiHive.h"

// Hive against the standard containers people would otherwise reach for: std::list for stable
// addresses with O(1) erase, std::vector as the iteration baseline (which has neither).

namespace {
    /// A cache line of payload, to see how element size changes the picture.
    struct Wide {
        std::int64_t value;
        std::array<std::int64_t, 7> padding{};

        explicit Wide(const std::int64_t v): value(v) {}
    };

    std::int64_t value_of(const std::int64_t v) {
        return v;
    }

    std::int64_t value_of(const Wide& w) {
        return w.value;
    }

    template<typename Container>
    void fill(Container& c, const std::int64_t n) {
        for (std::int64_t i = 0; i < n; ++i) {
            c.emplace(c.end(), i);
        }
    }

    template<typename T>
    void fill(scoof::Hive<T>& c, const std::int64_t n) {
        for (std::int64_t i = 0; i < n; ++i) {
            c.emplace(i);
        }
    }

    /// Erases about `percent` of the elements, scattered at random.
    template<typename Container>
    void erase_scattered(Container& c, const std::int64_t percent) {
        std::mt19937 rng(1);
        std::uniform_int_distribution<std::int64_t> dist(0, 99);
        if constexpr (requires { c.erase(c.begin()); c.data(); }) { // vector: compact, as it has no holes
            std::erase_if(c, [&](const auto&) { return dist(rng) < percent; });
        } else {
            for (auto it = c.begin(); it != c.end();) {
                it = dist(rng) < percent ? c.erase(it) : std::next(it);
            }
        }
    }
}

// ---- Insertion -------------------------------------------------------------------------------------

template<typename Container>
void BM_Insert(benchmark::State& state) {
    for (auto _: state) {
        Container c;
        fill(c, state.range(0));
        benchmark::DoNotOptimize(c);
    }
    state.SetItemsProcessed(state.iterations() * state.range(0));
}

BENCHMARK(BM_Insert<scoof::Hive<std::int64_t>>)->RangeMultiplier(16)->Range(1 << 8, 1 << 20);
BENCHMARK(BM_Insert<std::list<std::int64_t>>)->RangeMultiplier(16)->Range(1 << 8, 1 << 20);
BENCHMARK(BM_Insert<std::vector<std::int64_t>>)->RangeMultiplier(16)->Range(1 << 8, 1 << 20);

// ---- Iteration -------------------------------------------------------------------------------------

/// Sums 1M elements after erasing range(0) percent of them at random.
template<typename Container>
void BM_Iterate(benchmark::State& state) {
    Container c;
    fill(c, 1 << 20);
    erase_scattered(c, state.range(0));

    for (auto _: state) {
        std::int64_t sum = 0;
        for (const auto& element: c) {
            sum += value_of(element);
        }
        benchmark::DoNotOptimize(sum);
    }
    state.SetItemsProcessed(state.iterations() * static_cast<std::int64_t>(std::distance(c.begin(), c.end())));
}

BENCHMARK(BM_Iterate<scoof::Hive<std::int64_t>>)->Arg(0)->Arg(50)->Arg(90);
BENCHMARK(BM_Iterate<std::list<std::int64_t>>)->Arg(0)->Arg(50)->Arg(90);
BENCHMARK(BM_Iterate<std::vector<std::int64_t>>)->Arg(0)->Arg(50)->Arg(90);
BENCHMARK(BM_Iterate<scoof::Hive<Wide>>)->Arg(0)->Arg(50);
BENCHMARK(BM_Iterate<std::list<Wide>>)->Arg(0)->Arg(50);

/// Hive::for_each over the same elements: a plain loop over each block without erasures.
template<typename T>
void BM_ForEach(benchmark::State& state) {
    scoof::Hive<T> c;
    fill(c, 1 << 20);
    erase_scattered(c, state.range(0));

    for (auto _: state) {
        std::int64_t sum = 0;
        c.for_each([&](const T& element) { sum += value_of(element); });
        benchmark::DoNotOptimize(sum);
    }
    state.SetItemsProcessed(state.iterations() * static_cast<std::int64_t>(c.size()));
}
BENCHMARK(BM_ForEach<std::int64_t>)->Arg(0)->Arg(1)->Arg(50)->Arg(90);
BENCHMARK(BM_ForEach<Wide>)->Arg(0)->Arg(50);

// ---- Churn -----------------------------------------------------------------------------------------

/// Steady state of range(0) elements: erase one at random (by a held iterator), insert one.
template<typename Container>
void BM_Churn(benchmark::State& state) {
    const auto n = static_cast<std::size_t>(state.range(0));
    Container c;
    std::vector<typename Container::iterator> handles;
    handles.reserve(n);
    for (std::size_t i = 0; i < n; ++i) {
        if constexpr (requires { c.emplace(0); }) {
            handles.push_back(c.emplace(static_cast<std::int64_t>(i)));
        } else {
            handles.push_back(c.emplace(c.end(), static_cast<std::int64_t>(i)));
        }
    }

    std::mt19937 rng(1);
    std::uniform_int_distribution<std::size_t> pick(0, n - 1);
    std::int64_t next = 0;
    for (auto _: state) {
        auto& handle = handles[pick(rng)];
        c.erase(handle);
        if constexpr (requires { c.emplace(next); }) {
            handle = c.emplace(next++);
        } else {
            handle = c.emplace(c.end(), next++);
        }
    }
    state.SetItemsProcessed(state.iterations());
}

BENCHMARK(BM_Churn<scoof::Hive<std::int64_t>>)->Arg(1 << 10)->Arg(1 << 20);
BENCHMARK(BM_Churn<std::list<std::int64_t>>)->Arg(1 << 10)->Arg(1 << 20);

// ---- MultiHive -------------------------------------------------------------------------------------

namespace {
    struct Quote {
        std::int64_t px;
    };

    struct Trade {
        std::int64_t qty;
    };

    struct Bar {
        std::int64_t close;
    };

    std::int64_t value_of(const Quote& q) {
        return q.px;
    }

    std::int64_t value_of(const Trade& t) {
        return t.qty;
    }

    std::int64_t value_of(const Bar& b) {
        return b.close;
    }

    constexpr std::int64_t MIXED = 1 << 20;
}

/// for_each: one tight loop per type.
static void BM_MultiHiveForEach(benchmark::State& state) {
    scoof::MultiHive<Quote, Trade, Bar> multi;
    for (std::int64_t i = 0; i < MIXED; ++i) {
        multi.emplace<Quote>(i);
        multi.emplace<Trade>(i);
        multi.emplace<Bar>(i);
    }
    for (auto _: state) {
        std::int64_t sum = 0;
        multi.for_each([&](const auto& element) { sum += value_of(element); });
        benchmark::DoNotOptimize(sum);
    }
    state.SetItemsProcessed(state.iterations() * 3 * MIXED);
}
BENCHMARK(BM_MultiHiveForEach);

/// Range-for over Refs: one visit per element.
static void BM_MultiHiveRangeFor(benchmark::State& state) {
    scoof::MultiHive<Quote, Trade, Bar> multi;
    for (std::int64_t i = 0; i < MIXED; ++i) {
        multi.emplace<Quote>(i);
        multi.emplace<Trade>(i);
        multi.emplace<Bar>(i);
    }
    for (auto _: state) {
        std::int64_t sum = 0;
        for (const auto item: multi) {
            sum += item.visit([](const auto& element) { return value_of(element); });
        }
        benchmark::DoNotOptimize(sum);
    }
    state.SetItemsProcessed(state.iterations() * 3 * MIXED);
}
BENCHMARK(BM_MultiHiveRangeFor);

/// The usual alternative: one vector of variants, interleaved, visited element by element.
static void BM_VectorOfVariants(benchmark::State& state) {
    std::vector<std::variant<Quote, Trade, Bar>> mixed;
    mixed.reserve(3 * MIXED);
    for (std::int64_t i = 0; i < MIXED; ++i) {
        mixed.emplace_back(Quote{i});
        mixed.emplace_back(Trade{i});
        mixed.emplace_back(Bar{i});
    }
    for (auto _: state) {
        std::int64_t sum = 0;
        for (const auto& item: mixed) {
            sum += std::visit([](const auto& element) { return value_of(element); }, item);
        }
        benchmark::DoNotOptimize(sum);
    }
    state.SetItemsProcessed(state.iterations() * 3 * MIXED);
}
BENCHMARK(BM_VectorOfVariants);
