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

// ---- Names and topics as strings ----------------------------------------------------------------

/// Topics longer than std::string keeps inline (15), as instrument names often are.
static void BM_PublishLongTopic(benchmark::State& state) {
    Bus bus;
    std::int64_t sink = 0;
    subscribe_all(bus, "data.quotes.BTCUSDT-PERPETUAL.*", 8, sink);
    const std::string topic = "data.quotes.BTCUSDT-PERPETUAL.BINANCE-FUTURES";
    for (auto _: state) {
        benchmark::DoNotOptimize(bus.publish(topic, Quote{1}));
    }
    benchmark::DoNotOptimize(sink);
    state.SetItemsProcessed(state.iterations());
}
BENCHMARK(BM_PublishLongTopic);

/// Point-to-point: looks the endpoint up by name among range(0) of them.
static void BM_Send(benchmark::State& state) {
    Bus bus;
    std::int64_t sink = 0;
    std::vector<std::string> names;
    for (std::int64_t i = 0; i < state.range(0); ++i) {
        names.push_back("exec.binance.account-" + std::to_string(i));
        static_cast<void>(bus.register_endpoint<Quote>(names.back(), [&sink](const Quote& q) { sink += q.px; }));
    }
    std::size_t next = 0;
    for (auto _: state) {
        benchmark::DoNotOptimize(bus.send(names[next], Quote{1}));
        next = (next + 1) % names.size();
    }
    benchmark::DoNotOptimize(sink);
    state.SetItemsProcessed(state.iterations());
}
BENCHMARK(BM_Send)->Arg(4)->Arg(256);

/// Request to a named service, answered at once.
static void BM_RequestResponse(benchmark::State& state) {
    Bus bus;
    std::int64_t sink = 0;
    static_cast<void>(bus.register_service<Quote>("data.history.quotes", [&bus](const Bus::CorrelationId id, const Quote& q) {
        static_cast<void>(bus.response(id, Quote{q.px + 1}));
    }));
    for (auto _: state) {
        benchmark::DoNotOptimize(bus.request<Quote>("data.history.quotes", Quote{1}, [&sink](const Quote& q) { sink += q.px; }));
    }
    benchmark::DoNotOptimize(sink);
    state.SetItemsProcessed(state.iterations());
}
BENCHMARK(BM_RequestResponse);

/// A subscription coming and going between publishes: each one empties the topic cache, so the
/// publish matches every pattern again and caches the topic anew.
static void BM_ChurnThenPublish(benchmark::State& state) {
    Bus bus;
    std::int64_t sink = 0;
    subscribe_all(bus, "data.quotes.*", state.range(0), sink);
    const std::string topic = "data.quotes.BTCUSDT-PERPETUAL";
    for (auto _: state) {
        const auto id = bus.subscribe<Trade>("data.trades.BTCUSDT-PERPETUAL.*", [&sink](const Trade& t) { sink += t.qty; });
        static_cast<void>(bus.unsubscribe(id));
        benchmark::DoNotOptimize(bus.publish(topic, Quote{1}));
    }
    benchmark::DoNotOptimize(sink);
    state.SetItemsProcessed(state.iterations());
}
BENCHMARK(BM_ChurnThenPublish)->Arg(8)->Arg(64);
