#include <benchmark/benchmark.h>

#include <cstdint>
#include <string>
#include <vector>

#include "bus/MessageBus.h"

namespace {
    struct Quote {
        std::int64_t px;
    };

    struct Trade {
        std::int64_t qty;
    };

    using Bus = scoof::MessageBus<Quote, Trade>;

    /// range(0) Quote subscribers on the topic, plus as many Trade subscribers that must be skipped.
    void subscribe_all(Bus& bus, const std::string& pattern, const std::int64_t count, std::int64_t& sink) {
        for (std::int64_t i = 0; i < count; ++i) {
            static_cast<void>(bus.subscribe<Quote>(pattern, [&sink](const Quote& q) { sink += q.px; }));
            static_cast<void>(bus.subscribe<Trade>(pattern, [&sink](const Trade& t) { sink += t.qty; }));
        }
    }
}

/// Repeated topic: matches come from the topic cache.
static void BM_PublishExactTopic(benchmark::State& state) {
    Bus bus;
    std::int64_t sink = 0;
    subscribe_all(bus, "data.quotes.BTCUSDT", state.range(0), sink);
    for (auto _: state) {
        benchmark::DoNotOptimize(bus.publish("data.quotes.BTCUSDT", Quote{1}));
    }
    benchmark::DoNotOptimize(sink);
    state.SetItemsProcessed(state.iterations());
}
BENCHMARK(BM_PublishExactTopic)->Arg(1)->Arg(8)->Arg(64);

/// Same, with wildcard subscriptions: the glob match only runs on a cache miss.
static void BM_PublishWildcardTopic(benchmark::State& state) {
    Bus bus;
    std::int64_t sink = 0;
    subscribe_all(bus, "data.quotes.*", state.range(0), sink);
    for (auto _: state) {
        benchmark::DoNotOptimize(bus.publish("data.quotes.BTCUSDT", Quote{1}));
    }
    benchmark::DoNotOptimize(sink);
    state.SetItemsProcessed(state.iterations());
}
BENCHMARK(BM_PublishWildcardTopic)->Arg(1)->Arg(8)->Arg(64);

/// Publishing a variant: one visit, then the same typed dispatch.
static void BM_PublishVariant(benchmark::State& state) {
    Bus bus;
    std::int64_t sink = 0;
    subscribe_all(bus, "data.quotes.BTCUSDT", 8, sink);
    const Bus::Message message = Quote{1};
    for (auto _: state) {
        benchmark::DoNotOptimize(bus.publish("data.quotes.BTCUSDT", message));
    }
    benchmark::DoNotOptimize(sink);
    state.SetItemsProcessed(state.iterations());
}
BENCHMARK(BM_PublishVariant);

/// Many distinct topics against range(0) patterns: the first publish per topic fills the cache.
static void BM_PublishManyTopics(benchmark::State& state) {
    Bus bus;
    std::int64_t sink = 0;
    for (std::int64_t i = 0; i < state.range(0); ++i) {
        static_cast<void>(bus.subscribe<Quote>("data.quotes.SYM" + std::to_string(i) + "*", [&sink](const Quote& q) { sink += q.px; }));
    }
    std::vector<std::string> topics;
    for (int i = 0; i < 1024; ++i) {
        topics.push_back("data.quotes.SYM" + std::to_string(i % 97) + ".X" + std::to_string(i));
    }
    std::size_t next = 0;
    for (auto _: state) {
        benchmark::DoNotOptimize(bus.publish(topics[next], Quote{1}));
        next = (next + 1) % topics.size();
    }
    benchmark::DoNotOptimize(sink);
    state.SetItemsProcessed(state.iterations());
}
BENCHMARK(BM_PublishManyTopics)->Arg(16)->Arg(256);
