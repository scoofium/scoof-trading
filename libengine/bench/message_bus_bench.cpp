#include <benchmark/benchmark.h>

#include <cstdint>
#include <string>
#include <vector>

#include "engine/bus/MessageBus.h"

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
            bus.subscribe<Quote>(pattern, [&sink](const Quote& q) { sink += q.px; }).release();
            bus.subscribe<Trade>(pattern, [&sink](const Trade& t) { sink += t.qty; }).release();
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
        bus.subscribe<Quote>("data.quotes.SYM" + std::to_string(i) + "*", [&sink](const Quote& q) { sink += q.px; }).release();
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
        if (!bus.register_endpoint<Quote>(names.back(), [&sink](const Quote& q) { sink += q.px; })) {
            state.SkipWithError("an endpoint refused");
            return;
        }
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
    const bool registered = bus.register_service<Quote, Quote>("data.history.quotes", [](const Quote& q, Bus::Responder<Quote> reply) {
        reply(Quote{q.px + 1});
    });
    if (!registered) {
        state.SkipWithError("the service refused");
        return;
    }
    for (auto _: state) {
        benchmark::DoNotOptimize(bus.request<Quote>("data.history.quotes", Quote{1}, [&sink](const Quote& q) { sink += q.px; }));
    }
    benchmark::DoNotOptimize(sink);
    state.SetItemsProcessed(state.iterations());
}
BENCHMARK(BM_RequestResponse);

/// A subscription coming and going between publishes, while range(0) others stay.
static void BM_ChurnThenPublish(benchmark::State& state) {
    Bus bus;
    std::int64_t sink = 0;
    subscribe_all(bus, "data.quotes.*", state.range(0), sink);
    const std::string topic = "data.quotes.BTCUSDT-PERPETUAL";
    for (auto _: state) {
        bus.subscribe<Trade>("data.trades.BTCUSDT-PERPETUAL.*", [&sink](const Trade& t) { sink += t.qty; }).unsubscribe();
        benchmark::DoNotOptimize(bus.publish(topic, Quote{1}));
    }
    benchmark::DoNotOptimize(sink);
    state.SetItemsProcessed(state.iterations());
}
BENCHMARK(BM_ChurnThenPublish)->Arg(8)->Arg(64);

// ---- Handles ------------------------------------------------------------------------------------

/// As BM_PublishExactTopic, through a Topic handle resolved once: no hashing, no lookup.
static void BM_PublishTopicHandle(benchmark::State& state) {
    Bus bus;
    std::int64_t sink = 0;
    subscribe_all(bus, "data.quotes.BTCUSDT", state.range(0), sink);
    const scoof::Topic<Quote> topic("data.quotes.BTCUSDT");
    for (auto _: state) {
        benchmark::DoNotOptimize(bus.publish(topic, Quote{1}));
    }
    benchmark::DoNotOptimize(sink);
    state.SetItemsProcessed(state.iterations());
}
BENCHMARK(BM_PublishTopicHandle)->Arg(1)->Arg(8)->Arg(64);

/// As BM_PublishLongTopic, through a Topic handle.
static void BM_PublishLongTopicHandle(benchmark::State& state) {
    Bus bus;
    std::int64_t sink = 0;
    subscribe_all(bus, "data.quotes.BTCUSDT-PERPETUAL.*", 8, sink);
    const scoof::Topic<Quote> topic("data.quotes.BTCUSDT-PERPETUAL.BINANCE-FUTURES");
    for (auto _: state) {
        benchmark::DoNotOptimize(bus.publish(topic, Quote{1}));
    }
    benchmark::DoNotOptimize(sink);
    state.SetItemsProcessed(state.iterations());
}
BENCHMARK(BM_PublishLongTopicHandle);

/// As BM_Send, through an Endpoint handle per name.
static void BM_SendEndpointHandle(benchmark::State& state) {
    Bus bus;
    std::int64_t sink = 0;
    std::vector<scoof::Endpoint<Quote>> endpoints;
    for (std::int64_t i = 0; i < state.range(0); ++i) {
        const auto name = "exec.binance.account-" + std::to_string(i);
        if (!bus.register_endpoint<Quote>(name, [&sink](const Quote& q) { sink += q.px; })) {
            state.SkipWithError("an endpoint refused");
            return;
        }
        endpoints.emplace_back(name);
    }
    std::size_t next = 0;
    for (auto _: state) {
        benchmark::DoNotOptimize(bus.send(endpoints[next], Quote{1}));
        next = (next + 1) % endpoints.size();
    }
    benchmark::DoNotOptimize(sink);
    state.SetItemsProcessed(state.iterations());
}
BENCHMARK(BM_SendEndpointHandle)->Arg(4)->Arg(256);
