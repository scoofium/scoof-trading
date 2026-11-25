#include <benchmark/benchmark.h>

#include <chrono>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "engine/data/DataEngine.h"
#include "model/Message.h"

// The DataEngine's own costs: caching and publishing data, routing commands and requests. Keys and
// ids come short (7 characters, inline in any string) and long (past std::string's 15 inline
// characters), as instrument and client names do.

namespace {
    using std::chrono::milliseconds;

    struct Quote final: scoof::Message {
        Quote(std::string instrument, const std::int64_t bid, const milliseconds ts):
            Message(ts, ts),
            instrument(std::move(instrument)),
            bid(bid) {}

        std::string instrument;
        std::int64_t bid;
    };
}

template<>
struct scoof::DataTraits<Quote> {
    static constexpr std::string_view name = "quotes";

    static std::string_view key(const Quote& q) noexcept {
        return q.instrument;
    }
};

namespace {
    using Engine = scoof::DataEngine<Quote>;
    using Bus = Engine::Bus;
    using Data = Engine::Data;

    const Engine::DataType QUOTES = Engine::DataType::of<Quote>();

    /// The string type of command and request fields, whichever the engine uses.
    using Key = decltype(Engine::Subscribe::key);

    /// Answers requests at once with nothing, and otherwise does no work.
    class NullClient final: public Engine::Client {
    public:
        explicit NullClient(const std::string& id, const std::optional<std::string>& venue = std::nullopt):
            Engine::Client(id, venue) {}

        void start() override {}
        void stop() override {}
        void reset() override {}
        void subscribe(Engine::DataType, std::string_view) override {}
        void unsubscribe(Engine::DataType, std::string_view) override {}

        void request(const Engine::RequestId id, const Engine::DataRequest&) override {
            handle_response(id, {});
        }
    };

    std::string instrument(const std::size_t index, const bool long_name) {
        // "BTC0001" or "BTCUSDT-PERPETUAL.BINANCE-0001"
        std::string number = std::to_string(index);
        number.insert(0, 4 - std::min<std::size_t>(4, number.size()), '0');
        return (long_name ? "BTCUSDT-PERPETUAL.BINANCE-" : "BTC") + number;
    }

    std::string client_id(const bool long_name) {
        return long_name ? "binance-futures-market-data" : "binance";
    }

    struct Fixture {
        explicit Fixture(const bool long_names, const std::size_t cache_capacity = 0):
            engine(bus, {.cache_capacity = cache_capacity}) {
            const auto id = client_id(long_names);
            if (!engine.register_client(std::make_unique<NullClient>(id, long_names ? "BINANCE-FUTURES" : "BNC")) || !engine.set_default_client(id)) {
                throw std::logic_error("the engine refused the benchmark's client");
            }
        }

        Bus bus;
        Engine engine;
    };
}

/// Data for range(0) instruments in turn, no subscribers: the cache and the publish.
static void BM_Process(benchmark::State& state) {
    const bool long_names = state.range(1) != 0;
    Fixture f(long_names);
    std::vector<Quote> quotes;
    for (std::int64_t i = 0; i < state.range(0); ++i) {
        quotes.emplace_back(instrument(static_cast<std::size_t>(i), long_names), i, milliseconds(1));
    }
    std::size_t next = 0;
    for (auto _: state) {
        benchmark::DoNotOptimize(f.engine.process(quotes[next]));
        next = next + 1 == quotes.size() ? 0 : next + 1;
    }
    state.SetItemsProcessed(state.iterations());
}
BENCHMARK(BM_Process)->ArgsProduct({{1, 1000}, {0, 1}})->ArgNames({"instruments", "long"});

/// As BM_Process, with one subscriber per instrument and a history of 16 kept per key.
static void BM_ProcessSubscribedWithHistory(benchmark::State& state) {
    const bool long_names = state.range(1) != 0;
    Fixture f(long_names, 16);
    std::int64_t sink = 0;
    f.bus.subscribe<Quote>("data.quotes.*", [&sink](const Quote& q) { sink += q.bid; }).release();
    std::vector<Quote> quotes;
    for (std::int64_t i = 0; i < state.range(0); ++i) {
        quotes.emplace_back(instrument(static_cast<std::size_t>(i), long_names), i, milliseconds(1));
    }
    std::size_t next = 0;
    for (auto _: state) {
        benchmark::DoNotOptimize(f.engine.process(quotes[next]));
        next = next + 1 == quotes.size() ? 0 : next + 1;
    }
    benchmark::DoNotOptimize(sink);
    state.SetItemsProcessed(state.iterations());
}
BENCHMARK(BM_ProcessSubscribedWithHistory)->ArgsProduct({{1, 1000}, {0, 1}})->ArgNames({"instruments", "long"});

/// A Subscribe and its Unsubscribe, routed to the default client: the client is told both times.
static void BM_SubscribeUnsubscribe(benchmark::State& state) {
    const bool long_names = state.range(0) != 0;
    Fixture f(long_names);
    const Engine::Command subscribe = Engine::Subscribe{.type = QUOTES, .key = Key(instrument(1, long_names))};
    const Engine::Command unsubscribe = Engine::Unsubscribe{.type = QUOTES, .key = Key(instrument(1, long_names))};
    for (auto _: state) {
        benchmark::DoNotOptimize(f.engine.execute(subscribe));
        benchmark::DoNotOptimize(f.engine.execute(unsubscribe));
    }
    state.SetItemsProcessed(state.iterations());
}
BENCHMARK(BM_SubscribeUnsubscribe)->Arg(0)->Arg(1)->ArgName("long");

/// As BM_SubscribeUnsubscribe, routed by client id and by venue.
static void BM_SubscribeUnsubscribeRouted(benchmark::State& state) {
    const bool long_names = state.range(0) != 0;
    const bool by_venue = state.range(1) != 0;
    Fixture f(long_names);
    std::optional<Key> client;
    std::optional<Key> venue;
    if (by_venue) {
        venue.emplace(long_names ? "BINANCE-FUTURES" : "BNC");
    } else {
        client.emplace(client_id(long_names));
    }
    const Engine::Command subscribe = Engine::Subscribe{.type = QUOTES, .key = Key(instrument(1, long_names)), .client_id = client, .venue = venue};
    const Engine::Command unsubscribe = Engine::Unsubscribe{.type = QUOTES, .key = Key(instrument(1, long_names)), .client_id = client, .venue = venue};
    for (auto _: state) {
        benchmark::DoNotOptimize(f.engine.execute(subscribe));
        benchmark::DoNotOptimize(f.engine.execute(unsubscribe));
    }
    state.SetItemsProcessed(state.iterations());
}
BENCHMARK(BM_SubscribeUnsubscribeRouted)->ArgsProduct({{0, 1}, {0, 1}})->ArgNames({"long", "venue"});

/// A request answered at once by the client.
static void BM_RequestResponse(benchmark::State& state) {
    const bool long_names = state.range(0) != 0;
    Fixture f(long_names);
    const Engine::DataRequest request{.type = QUOTES, .key = Key(instrument(1, long_names))};
    std::size_t answers = 0;
    for (auto _: state) {
        benchmark::DoNotOptimize(f.engine.request(request, [&answers](Engine::RequestId, std::span<const Data>) { ++answers; }));
    }
    benchmark::DoNotOptimize(answers);
    state.SetItemsProcessed(state.iterations());
}
BENCHMARK(BM_RequestResponse)->Arg(0)->Arg(1)->ArgName("long");
