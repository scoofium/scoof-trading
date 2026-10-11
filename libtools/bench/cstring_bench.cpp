#include <benchmark/benchmark.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <random>
#include <string>
#include <string_view>
#include <unordered_set>
#include <utility>
#include <vector>

#include "tools/str/CString.h"

// CString against std::string, at lengths around both small-string limits: CString<> keeps up to
// 14 characters inline and libstdc++'s std::string 15. Each benchmark runs for
//
// - std::string,
// - Immutable, CString<>: inline, or one heap block shared by every copy,
// - Fixed, CString<32>: always inline, so only for lengths that fit.
//
// The argument is the string length.

namespace {
    using Immutable = scoof::CString<>;
    using Fixed = scoof::CString<32>;

    template<typename S>
    S make(const std::string_view text) {
        if constexpr (requires { S::from_unchecked(text); }) {
            return S::from_unchecked(text);
        } else {
            return S(text);
        }
    }

    // Distinct text of exactly `length` characters, differing early so comparisons are not all
    // spent on a shared prefix.
    std::string text_of(const std::size_t index, const std::size_t length) {
        std::string text = std::to_string(index) + ":";
        text.resize(length, 'x');
        return text;
    }

    template<typename S>
    std::vector<S> make_many(const std::size_t count, const std::size_t length) {
        std::vector<S> result;
        result.reserve(count);
        for (std::size_t i = 0; i < count; ++i) {
            result.push_back(make<S>(text_of(i, length)));
        }
        return result;
    }

    std::size_t length_of(const benchmark::State& state) {
        return static_cast<std::size_t>(state.range(0));
    }

    // Every length for the types that hold any; only those that fit for Fixed.
    void all_lengths(benchmark::Benchmark* b) {
        for (const auto length: {7, 15, 30, 64, 256}) {
            b->Arg(length);
        }
    }

    void fixed_lengths(benchmark::Benchmark* b) {
        for (const auto length: {7, 15, 30}) {
            b->Arg(length);
        }
    }
}

#define CSTRING_BENCHMARK(name)                                  \
    BENCHMARK_TEMPLATE(name, std::string)->Apply(all_lengths);  \
    BENCHMARK_TEMPLATE(name, Immutable)->Apply(all_lengths);    \
    BENCHMARK_TEMPLATE(name, Fixed)->Apply(fixed_lengths)

// ---- Lifetime -----------------------------------------------------------------------------------

/// Builds from a view and destroys: the cost of taking in text, e.g. a symbol from a message.
template<typename S>
static void BM_Construct(benchmark::State& state) {
    const auto text = text_of(1, length_of(state));
    for (auto _: state) {
        S s = make<S>(text);
        benchmark::DoNotOptimize(s);
    }
}
CSTRING_BENCHMARK(BM_Construct);

/// Copies and destroys the copy: Immutable shares its block rather than allocating.
template<typename S>
static void BM_Copy(benchmark::State& state) {
    const S original = make<S>(text_of(1, length_of(state)));
    for (auto _: state) {
        S copy(original);
        benchmark::DoNotOptimize(copy);
    }
}
CSTRING_BENCHMARK(BM_Copy);

/// Moves back and forth between two strings: two moves per iteration.
template<typename S>
static void BM_Move(benchmark::State& state) {
    S a = make<S>(text_of(1, length_of(state)));
    S b;
    for (auto _: state) {
        // Each move is observed, so the compiler cannot fold the pair into nothing.
        b = std::move(a);
        benchmark::DoNotOptimize(b);
        a = std::move(b);
        benchmark::DoNotOptimize(a);
    }
}
CSTRING_BENCHMARK(BM_Move);

// ---- Comparison and lookup ----------------------------------------------------------------------

/// Two equal strings built separately: every character is compared.
template<typename S>
static void BM_EqualSeparate(benchmark::State& state) {
    const auto text = text_of(1, length_of(state));
    const S a = make<S>(text);
    const S b = make<S>(text);
    for (auto _: state) {
        benchmark::DoNotOptimize(a == b);
    }
}
CSTRING_BENCHMARK(BM_EqualSeparate);

/// A string and its copy: Immutable copies of a long string share their characters.
template<typename S>
static void BM_EqualCopies(benchmark::State& state) {
    const S a = make<S>(text_of(1, length_of(state)));
    const S b = a; // NOLINT(performance-unnecessary-copy-initialization)
    for (auto _: state) {
        benchmark::DoNotOptimize(a == b);
    }
}
CSTRING_BENCHMARK(BM_EqualCopies);

/// Sorts 10'000 strings in random order: comparisons, and the moves and swaps of sorting.
template<typename S>
static void BM_Sort(benchmark::State& state) {
    auto strings = make_many<S>(10'000, length_of(state));
    std::shuffle(strings.begin(), strings.end(), std::mt19937(1));
    for (auto _: state) {
        state.PauseTiming();
        auto work = strings;
        state.ResumeTiming();
        std::ranges::sort(work);
        benchmark::DoNotOptimize(work.data());
    }
    state.SetItemsProcessed(state.iterations() * static_cast<std::int64_t>(strings.size()));
}
CSTRING_BENCHMARK(BM_Sort);

template<typename S>
static void BM_Hash(benchmark::State& state) {
    const auto strings = make_many<S>(1000, length_of(state));
    const std::hash<S> hash;
    std::size_t i = 0;
    for (auto _: state) {
        benchmark::DoNotOptimize(hash(strings[i]));
        i = (i + 1) % strings.size();
    }
}
CSTRING_BENCHMARK(BM_Hash);

/// Finds keys in a set of 1000, e.g. an instrument by its symbol.
template<typename S>
static void BM_SetLookup(benchmark::State& state) {
    const auto keys = make_many<S>(1000, length_of(state));
    const std::unordered_set<S> set(keys.begin(), keys.end());
    const auto probes = make_many<S>(1000, length_of(state)); // equal to the keys, not copies of them
    std::size_t i = 0;
    for (auto _: state) {
        benchmark::DoNotOptimize(set.find(probes[i]));
        i = (i + 1) % probes.size();
    }
}
CSTRING_BENCHMARK(BM_SetLookup);

// ---- Containers ---------------------------------------------------------------------------------

/// Fills a vector with copies of 1000 strings, as when fanning a message out to subscribers.
template<typename S>
static void BM_VectorOfCopies(benchmark::State& state) {
    const auto strings = make_many<S>(1000, length_of(state));
    for (auto _: state) {
        std::vector<S> copies;
        copies.reserve(strings.size());
        for (const auto& s: strings) {
            copies.push_back(s);
        }
        benchmark::DoNotOptimize(copies.data());
    }
    state.SetItemsProcessed(state.iterations() * static_cast<std::int64_t>(strings.size()));
    state.counters["sizeof"] = static_cast<double>(sizeof(S));
}
CSTRING_BENCHMARK(BM_VectorOfCopies);
