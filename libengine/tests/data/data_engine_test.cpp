#include <gtest/gtest.h>

#include <chrono>
#include <cstdint>
#include <format>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "engine/data/ComponentState.h"
#include "engine/data/DataEngine.h"
#include "engine/data/DataEngineError.h"
#include "model/Message.h"
#include "model/book/OrderBook.h"
#include "model/book/OrderBookDeltas.h"
#include "model/tick/QuoteTick.h"

using namespace std::chrono_literals;
using std::chrono::milliseconds;

namespace {
    struct Quote final: scoof::Message {
        Quote(std::string instrument, const int bid, const milliseconds ts):
            Message(ts, ts),
            instrument(std::move(instrument)),
            bid(bid) {}

        std::string instrument;
        int bid;
    };

    struct Trade final: scoof::Message {
        Trade(std::string instrument, const int qty, const milliseconds ts):
            Message(ts, ts),
            instrument(std::move(instrument)),
            qty(qty) {}

        std::string instrument;
        int qty;
    };

    /// Keyed by a string built on the fly, unlike Quote and Trade.
    struct Bar final: scoof::Message {
        Bar(std::string instrument, std::string spec, const int close, const milliseconds ts):
            Message(ts, ts),
            instrument(std::move(instrument)),
            spec(std::move(spec)),
            close(close) {}

        std::string instrument;
        std::string spec;
        int close;
    };
}

template<>
struct scoof::DataTraits<Quote> {
    static constexpr std::string_view name = "quotes";

    static std::string_view key(const Quote& q) noexcept {
        return q.instrument;
    }
};

template<>
struct scoof::DataTraits<Trade> {
    static constexpr std::string_view name = "trades";

    static std::string_view key(const Trade& t) noexcept {
        return t.instrument;
    }
};

template<>
struct scoof::DataTraits<Bar> {
    static constexpr std::string_view name = "bars";

    static std::string key(const Bar& b) {
        return b.instrument + "-" + b.spec;
    }
};

using Engine = scoof::DataEngine<Quote, Trade, Bar>;
using Bus = Engine::Bus;
using Data = Engine::Data;
using DataType = Engine::DataType;
using RequestId = Engine::RequestId;
using scoof::ComponentState;
using scoof::DataEngineError;

namespace {
    const DataType QUOTES = DataType::of<Quote>();
    const DataType TRADES = DataType::of<Trade>();

    class MockClient final: public Engine::Client {
    public:
        explicit MockClient(std::string id, std::optional<std::string> venue = std::nullopt):
            Engine::Client(std::move(id), std::move(venue)) {}

        void start() override {
            log.emplace_back("start");
        }

        void stop() override {
            log.emplace_back("stop");
        }

        void reset() override {
            log.emplace_back("reset");
        }

        void subscribe(const DataType type, const std::string_view key) override {
            log.push_back(std::format("subscribe:{}:{}", type.name(), key));
            if (on_subscribe) {
                on_subscribe(type, key);
            }
        }

        void unsubscribe(const DataType type, const std::string_view key) override {
            log.push_back(std::format("unsubscribe:{}:{}", type.name(), key));
        }

        void request(const RequestId id, const Engine::DataRequest& request) override {
            requests.emplace_back(id, request);
            log.push_back(std::format("request:{}:{}", request.type.name(), request.key));
            if (answer_immediately) {
                handle_response(id, *answer_immediately);
            }
        }

        bool push(const Data& data) {
            return handle_data(data);
        }

        bool respond(const RequestId id, const std::vector<Data>& data) {
            return handle_response(id, data);
        }

        std::vector<std::string> log;
        std::vector<std::pair<RequestId, Engine::DataRequest>> requests;
        std::function<void(DataType, std::string_view)> on_subscribe;
        std::optional<std::vector<Data>> answer_immediately;
    };

    /// Records a summary of everything, of any data type, published on the patterns it listens to.
    struct BusRecorder {
        std::vector<std::string> log;

        void listen(Bus& bus, const std::string& pattern) {
            listen<Quote>(bus, pattern);
            listen<Trade>(bus, pattern);
            listen<Bar>(bus, pattern);
        }

        template<typename T>
        void listen(Bus& bus, const std::string& pattern) {
            // Released: kept for the life of the bus, beyond this call.
            bus.subscribe<T>(pattern, [this](const T& item) { log.push_back(describe(item)); }).release();
        }

        static std::string describe(const Quote& q) {
            return std::format("quote:{}:{}", q.instrument, q.bid);
        }

        static std::string describe(const Trade& t) {
            return std::format("trade:{}:{}", t.instrument, t.qty);
        }

        static std::string describe(const Bar& b) {
            return std::format("bar:{}-{}:{}", b.instrument, b.spec, b.close);
        }

        static std::string describe(const Data& data) {
            return std::visit([](const auto& item) { return describe(item); }, data);
        }
    };

    MockClient& add_client(Engine& engine, std::string id, std::optional<std::string> venue = std::nullopt) {
        auto client = std::make_unique<MockClient>(std::move(id), std::move(venue));
        auto& ref = *client;
        EXPECT_TRUE(engine.register_client(std::move(client)).has_value());
        return ref;
    }

    Engine::Subscribe subscribe(const DataType type, const std::string_view key) {
        return {.type = type, .key = scoof::CString<>(key)};
    }

    Engine::Unsubscribe unsubscribe(const DataType type, const std::string_view key) {
        return {.type = type, .key = scoof::CString<>(key)};
    }

    class DataEngineTest: public ::testing::Test {
    protected:
        Bus bus;
        Engine engine{bus};
        BusRecorder published;
    };
}

// ---- Types and topics ---------------------------------------------------------------------------

TEST(DataEngineTypes, DataTypeTagsTheEngineTypes) {
    static_assert(DataType::of<Quote>().index() == 0);
    static_assert(DataType::of<Bar>().index() == 2);
    static_assert(DataType::of<Trade>().name() == "trades");
    static_assert(DataType::of<Quote>().is<Quote>());
    static_assert(!DataType::of<Quote>().is<Trade>());
    static_assert(!DataType::of<Quote>().is<int>());
    static_assert(DataType::of<Quote>() != DataType::of<Trade>());

    const Data trade = Trade("BTC", 1, 1ms);
    EXPECT_EQ(DataType::of(trade), TRADES);
}

TEST(DataEngineTypes, TopicIsDataNameKey) {
    EXPECT_EQ(Engine::topic<Quote>("BTCUSDT.BINANCE"), "data.quotes.BTCUSDT.BINANCE");
    EXPECT_EQ(Engine::topic(TRADES, "ETH"), "data.trades.ETH");
}

// ---- Lifecycle ----------------------------------------------------------------------------------

TEST_F(DataEngineTest, StartAndStopDriveRegisteredClients) {
    auto& client = add_client(engine, "A");
    EXPECT_EQ(engine.state(), ComponentState::Ready);

    EXPECT_TRUE(engine.start().has_value());
    EXPECT_EQ(engine.start().error(), DataEngineError::InvalidState);

    EXPECT_TRUE(engine.stop().has_value());
    EXPECT_EQ(engine.state(), ComponentState::Stopped);
    EXPECT_EQ(engine.stop().error(), DataEngineError::InvalidState);

    EXPECT_TRUE(engine.start().has_value()); // restart from Stopped
    EXPECT_EQ(client.log, (std::vector<std::string>{"start", "stop", "start"}));
}

TEST_F(DataEngineTest, ClientRegisteredWhileRunningIsStarted) {
    ASSERT_TRUE(engine.start().has_value());
    auto& client = add_client(engine, "late");
    EXPECT_EQ(client.log, std::vector<std::string>{"start"});
}

TEST_F(DataEngineTest, ResetIsRefusedWhileRunning) {
    auto& client = add_client(engine, "A");
    ASSERT_TRUE(engine.start().has_value());
    EXPECT_EQ(engine.reset().error(), DataEngineError::InvalidState);

    ASSERT_TRUE(engine.stop().has_value());
    EXPECT_TRUE(engine.reset().has_value());
    EXPECT_EQ(engine.state(), ComponentState::Ready);
    EXPECT_EQ(client.log, (std::vector<std::string>{"start", "stop", "reset"}));
}

TEST_F(DataEngineTest, ResetForgetsStateButKeepsClientsAndRouting) {
    auto& client = add_client(engine, "A");
    ASSERT_TRUE(engine.set_default_client("A").has_value());
    ASSERT_TRUE(engine.execute(subscribe(QUOTES, "BTC")).has_value());
    const auto result = engine.process(Quote("BTC", 100, 1ms));
    ASSERT_TRUE(result);
    bool answered = false;
    const auto old_id = engine.request({.type = QUOTES, .key = "BTC"}, [&](RequestId, auto) { answered = true; });
    ASSERT_TRUE(old_id.has_value());

    ASSERT_TRUE(engine.reset().has_value());
    EXPECT_TRUE(engine.subscriptions().empty());
    EXPECT_EQ(engine.last<Quote>("BTC"), nullptr);
    EXPECT_EQ(engine.pending_requests(), 0u);
    EXPECT_EQ(engine.command_count(), 0u);
    EXPECT_EQ(engine.data_count(), 0u);
    EXPECT_EQ(engine.request_count(), 0u);
    EXPECT_EQ(engine.registered_clients(), std::vector<std::string>{"A"});
    EXPECT_EQ(engine.default_client(), "A");

    EXPECT_FALSE(client.respond(*old_id, {})); // the forgotten request stays forgotten
    EXPECT_FALSE(answered);

    client.log.clear();
    ASSERT_TRUE(engine.execute(subscribe(QUOTES, "BTC")).has_value());
    EXPECT_EQ(client.log, std::vector<std::string>{"subscribe:quotes:BTC"}); // forwarded afresh
    const auto new_id = engine.request({.type = QUOTES, .key = "BTC"}, {});
    ASSERT_TRUE(new_id.has_value());
    EXPECT_GT(*new_id, *old_id); // ids are never reused
}

TEST_F(DataEngineTest, ResetIsRefusedWhilePublishing) {
    std::optional<std::expected<void, DataEngineError>> result;
    [[maybe_unused]]
    const auto sub = bus.subscribe<Quote>("data.*", [&](const Quote&) { result = engine.reset(); });

    const auto process_result = engine.process(Quote("BTC", 1, 1ms));
    ASSERT_TRUE(process_result);
    ASSERT_TRUE(result.has_value());
    EXPECT_EQ(result->error(), DataEngineError::InvalidState);
    EXPECT_NE(engine.last<Quote>("BTC"), nullptr);
    EXPECT_TRUE(engine.reset().has_value()); // fine once the publish is over
}

// ---- Clients and routing ------------------------------------------------------------------------

TEST_F(DataEngineTest, DuplicateClientIdIsRejectedAndKeepsOriginal) {
    auto& first = add_client(engine, "A");
    const auto result = engine.register_client(std::make_unique<MockClient>("A"));
    EXPECT_EQ(result.error(), DataEngineError::DuplicateClient);
    EXPECT_EQ(engine.client("A"), &first);
}

TEST_F(DataEngineTest, NullClientIsRejected) {
    EXPECT_EQ(engine.register_client(nullptr).error(), DataEngineError::NoClient);
    EXPECT_TRUE(engine.registered_clients().empty());
}

TEST_F(DataEngineTest, RegisteredClientsAreSorted) {
    add_client(engine, "C");
    add_client(engine, "A");
    add_client(engine, "B");
    EXPECT_EQ(engine.registered_clients(), (std::vector<std::string>{"A", "B", "C"}));
    EXPECT_EQ(engine.client("nope"), nullptr);
}

TEST_F(DataEngineTest, RoutesByClientIdThenVenueThenDefault) {
    auto& binance = add_client(engine, "BINANCE", "BINANCE");
    auto& bybit = add_client(engine, "BYBIT", "BYBIT");
    auto& db = add_client(engine, "DB");
    ASSERT_TRUE(engine.set_default_client("DB").has_value());

    ASSERT_TRUE(engine.execute(Engine::Subscribe{.type = QUOTES, .key = "1", .venue = "BINANCE"}).has_value());
    ASSERT_TRUE(engine.execute(Engine::Subscribe{.type = QUOTES, .key = "2", .client_id = "BYBIT", .venue = "BINANCE"}).has_value());
    ASSERT_TRUE(engine.execute(Engine::Subscribe{.type = QUOTES, .key = "3", .venue = "OKX"}).has_value());
    ASSERT_TRUE(engine.execute(subscribe(QUOTES, "4")).has_value());

    EXPECT_EQ(binance.log, std::vector<std::string>{"subscribe:quotes:1"});
    EXPECT_EQ(bybit.log, std::vector<std::string>{"subscribe:quotes:2"});
    EXPECT_EQ(db.log, (std::vector<std::string>{"subscribe:quotes:3", "subscribe:quotes:4"}));
}

TEST_F(DataEngineTest, UnknownClientIdDoesNotFallBack) {
    auto& db = add_client(engine, "DB");
    ASSERT_TRUE(engine.set_default_client("DB").has_value());

    const auto result = engine.execute(Engine::Subscribe{.type = QUOTES, .key = "BTC", .client_id = "NOPE"});
    EXPECT_EQ(result.error(), DataEngineError::NoClient);
    EXPECT_TRUE(db.log.empty());
}

TEST_F(DataEngineTest, CommandWithoutRouteFails) {
    add_client(engine, "A");
    EXPECT_EQ(engine.execute(Engine::Subscribe{.type = QUOTES, .key = "BTC", .venue = "OKX"}).error(), DataEngineError::NoClient);
    EXPECT_EQ(engine.command_count(), 1u); // counted on receipt
    EXPECT_TRUE(engine.subscriptions().empty());
}

TEST_F(DataEngineTest, VenueRoutingCanBeReassigned) {
    auto& first = add_client(engine, "first", "BINANCE");
    auto& second = add_client(engine, "second");
    EXPECT_EQ(engine.register_venue_routing("nope", "BINANCE").error(), DataEngineError::NoClient);
    ASSERT_TRUE(engine.register_venue_routing("second", "BINANCE").has_value());

    ASSERT_TRUE(engine.execute(Engine::Subscribe{.type = QUOTES, .key = "BTC", .venue = "BINANCE"}).has_value());
    EXPECT_TRUE(first.log.empty());
    EXPECT_EQ(second.log, std::vector<std::string>{"subscribe:quotes:BTC"});
}

TEST_F(DataEngineTest, DefaultClientMustBeRegistered) {
    EXPECT_EQ(engine.set_default_client("nope").error(), DataEngineError::NoClient);
    EXPECT_FALSE(engine.default_client().has_value());
}

TEST_F(DataEngineTest, DeregisterHandsClientBackAndDetachesIt) {
    auto& client = add_client(engine, "A", "BINANCE");
    ASSERT_TRUE(engine.set_default_client("A").has_value());
    ASSERT_TRUE(engine.execute(subscribe(QUOTES, "BTC")).has_value());
    published.listen(bus, "data.*");

    const auto owned = engine.deregister_client(client.id()); // the id views the client itself
    ASSERT_EQ(owned.get(), &client);
    EXPECT_FALSE(client.is_registered());
    EXPECT_EQ(engine.client("A"), nullptr);
    EXPECT_FALSE(engine.default_client().has_value());
    EXPECT_TRUE(engine.subscriptions().empty());

    EXPECT_FALSE(client.push(Quote("BTC", 1, 1ms))); // detached: goes nowhere
    EXPECT_TRUE(published.log.empty());
    EXPECT_EQ(engine.data_count(), 0u);

    EXPECT_EQ(engine.execute(Engine::Subscribe{.type = QUOTES, .key = "BTC", .venue = "BINANCE"}).error(), DataEngineError::NoClient);
    EXPECT_EQ(engine.deregister_client("A"), nullptr);
}

TEST_F(DataEngineTest, DeregisterDropsPendingRequestsOfThatClient) {
    auto& a = add_client(engine, "A");
    auto& b = add_client(engine, "B");
    int answered = 0;
    const auto count = [&](RequestId, std::span<const Data>) { ++answered; };
    const auto id_a = engine.request({.type = QUOTES, .key = "BTC", .client_id = "A"}, count);
    const auto id_b = engine.request({.type = QUOTES, .key = "BTC", .client_id = "B"}, count);
    ASSERT_TRUE(id_a.has_value() && id_b.has_value());
    EXPECT_EQ(engine.pending_requests(), 2u);

    const auto owned = engine.deregister_client("A");
    EXPECT_EQ(engine.pending_requests(), 1u);
    EXPECT_FALSE(a.respond(*id_a, {}));
    EXPECT_FALSE(engine.response(*id_a, {}));
    EXPECT_TRUE(b.respond(*id_b, {}));
    EXPECT_EQ(answered, 1);
}

// ---- Subscriptions ------------------------------------------------------------------------------

TEST_F(DataEngineTest, SubscriptionsAreReferenceCounted) {
    auto& client = add_client(engine, "A");
    ASSERT_TRUE(engine.set_default_client("A").has_value());

    ASSERT_TRUE(engine.execute(subscribe(QUOTES, "BTC")).has_value());
    ASSERT_TRUE(engine.execute(subscribe(QUOTES, "BTC")).has_value());
    EXPECT_EQ(client.log, std::vector<std::string>{"subscribe:quotes:BTC"});
    EXPECT_EQ(engine.subscription_count(QUOTES, "BTC"), 2u);

    ASSERT_TRUE(engine.execute(unsubscribe(QUOTES, "BTC")).has_value());
    EXPECT_EQ(client.log.size(), 1u); // one subscriber is still left
    EXPECT_EQ(engine.subscription_count(QUOTES, "BTC"), 1u);

    ASSERT_TRUE(engine.execute(unsubscribe(QUOTES, "BTC")).has_value());
    EXPECT_EQ(client.log, (std::vector<std::string>{"subscribe:quotes:BTC", "unsubscribe:quotes:BTC"}));
    EXPECT_EQ(engine.subscription_count(QUOTES, "BTC"), 0u);

    EXPECT_EQ(engine.execute(unsubscribe(QUOTES, "BTC")).error(), DataEngineError::NotSubscribed);
    EXPECT_EQ(engine.command_count(), 5u);
}

TEST_F(DataEngineTest, SubscriptionsAreKeyedByTypeAndKey) {
    auto& client = add_client(engine, "A");
    ASSERT_TRUE(engine.set_default_client("A").has_value());

    ASSERT_TRUE(engine.execute(subscribe(QUOTES, "BTC")).has_value());
    ASSERT_TRUE(engine.execute(subscribe(TRADES, "BTC")).has_value());
    ASSERT_TRUE(engine.execute(subscribe(QUOTES, "ETH")).has_value());
    EXPECT_EQ(client.log, (std::vector<std::string>{"subscribe:quotes:BTC", "subscribe:trades:BTC", "subscribe:quotes:ETH"}));

    EXPECT_EQ(engine.execute(unsubscribe(TRADES, "ETH")).error(), DataEngineError::NotSubscribed);
}

TEST_F(DataEngineTest, SubscriptionsAreTrackedPerClient) {
    auto& a = add_client(engine, "A");
    auto& b = add_client(engine, "B");
    ASSERT_TRUE(engine.execute(Engine::Subscribe{.type = QUOTES, .key = "BTC", .client_id = "B"}).has_value());
    ASSERT_TRUE(engine.execute(Engine::Subscribe{.type = TRADES, .key = "BTC", .client_id = "A"}).has_value());
    ASSERT_TRUE(engine.execute(Engine::Subscribe{.type = QUOTES, .key = "BTC", .client_id = "A"}).has_value());
    ASSERT_TRUE(engine.execute(Engine::Subscribe{.type = QUOTES, .key = "BTC", .client_id = "A"}).has_value());

    EXPECT_EQ(engine.subscriptions(), (std::vector<Engine::SubscriptionInfo>{
        {"A", QUOTES, "BTC", 2},
        {"A", TRADES, "BTC", 1},
        {"B", QUOTES, "BTC", 1},
    }));
    EXPECT_EQ(engine.subscription_count(QUOTES, "BTC"), 3u);

    ASSERT_TRUE(engine.execute(Engine::Unsubscribe{.type = QUOTES, .key = "BTC", .client_id = "B"}).has_value());
    EXPECT_EQ(b.log.back(), "unsubscribe:quotes:BTC");
    EXPECT_EQ(a.log.back(), "subscribe:quotes:BTC"); // A still holds its own subscription
}

TEST_F(DataEngineTest, ClientMayEmitSnapshotWhileSubscribing) {
    auto& client = add_client(engine, "A");
    ASSERT_TRUE(engine.set_default_client("A").has_value());
    client.on_subscribe = [&](DataType, const std::string_view key) {
        client.push(Quote(std::string(key), 42, 1ms));
    };
    published.listen(bus, Engine::topic<Quote>("BTC"));

    ASSERT_TRUE(engine.execute(subscribe(QUOTES, "BTC")).has_value());
    EXPECT_EQ(published.log, std::vector<std::string>{"quote:BTC:42"});
    EXPECT_EQ(engine.subscription_count(QUOTES, "BTC"), 1u);
}

TEST_F(DataEngineTest, BusHandlerMayUnsubscribeWhileDataIsPublished) {
    auto& client = add_client(engine, "A");
    ASSERT_TRUE(engine.set_default_client("A").has_value());
    ASSERT_TRUE(engine.execute(subscribe(QUOTES, "BTC")).has_value());
    int seen = 0;
    [[maybe_unused]]
    const auto sub = bus.subscribe<Quote>(Engine::topic<Quote>("BTC"), [&](const Quote&) {
        ++seen;
        if (seen == 1) {
            EXPECT_TRUE(engine.execute(unsubscribe(QUOTES, "BTC")).has_value());
        }
    });

    EXPECT_TRUE(client.push(Quote("BTC", 1, 1ms)));
    EXPECT_EQ(client.log.back(), "unsubscribe:quotes:BTC");
    EXPECT_TRUE(client.push(Quote("BTC", 2, 2ms))); // still accepted and published
    EXPECT_EQ(seen, 2);
}

// ---- Data ---------------------------------------------------------------------------------------

TEST_F(DataEngineTest, ProcessPublishesOnTheTypedTopic) {
    published.listen(bus, "data.quotes.*");
    BusRecorder btc_trades;
    btc_trades.listen(bus, "data.trades.BTC");

    EXPECT_TRUE(engine.process(Quote("BTC", 100, 1ms)));
    EXPECT_TRUE(engine.process(Trade("BTC", 3, 2ms)));
    EXPECT_TRUE(engine.process(Quote("ETH", 50, 3ms)));
    EXPECT_TRUE(engine.process(Trade("ETH", 4, 4ms)));

    EXPECT_EQ(published.log, (std::vector<std::string>{"quote:BTC:100", "quote:ETH:50"}));
    EXPECT_EQ(btc_trades.log, std::vector<std::string>{"trade:BTC:3"});
    EXPECT_EQ(engine.data_count(), 4u);
}

TEST_F(DataEngineTest, ProcessAcceptsVariantOrConcreteType) {
    published.listen(bus, "data.*");
    const Data data = Trade("BTC", 7, 1ms);
    EXPECT_TRUE(engine.process(data));
    EXPECT_TRUE(engine.process(Trade("BTC", 8, 2ms)));
    EXPECT_EQ(published.log, (std::vector<std::string>{"trade:BTC:7", "trade:BTC:8"}));
}

TEST_F(DataEngineTest, ClientDataReachesTheBus) {
    auto& client = add_client(engine, "A");
    published.listen(bus, "data.*");
    EXPECT_TRUE(client.is_registered());
    EXPECT_TRUE(client.push(Quote("BTC", 1, 1ms)));
    EXPECT_EQ(published.log, std::vector<std::string>{"quote:BTC:1"});
}

TEST_F(DataEngineTest, CacheKeepsLastAndHistoryPerTypeAndKey) {
    const auto result1 = engine.process(Quote("BTC", 1, 1ms));
    const auto result2 = engine.process(Quote("BTC", 2, 2ms));
    const auto result3 = engine.process(Trade("BTC", 9, 3ms));

    ASSERT_TRUE(result1);
    ASSERT_TRUE(result2);
    ASSERT_TRUE(result3);

    ASSERT_NE(engine.last<Quote>("BTC"), nullptr);
    EXPECT_EQ(engine.last<Quote>("BTC")->bid, 2);
    EXPECT_EQ(engine.last<Trade>("BTC")->qty, 9);
    EXPECT_EQ(engine.last<Quote>("ETH"), nullptr);
    EXPECT_EQ(engine.last<Bar>("BTC"), nullptr);

    const auto& history = engine.history<Quote>("BTC");
    ASSERT_EQ(history.size(), 2u);
    EXPECT_EQ(history.front().bid, 1); // oldest first
    EXPECT_EQ(history.back().bid, 2);
    EXPECT_TRUE(engine.history<Quote>("ETH").empty());
}

TEST(DataEngineCache, CapacityEvictsOldest) {
    Bus bus;
    Engine engine(bus, {.cache_capacity = 2});
    for (int i = 1; i <= 4; ++i) {
        const auto result = engine.process(Quote("BTC", i, milliseconds(i)));
        ASSERT_TRUE(result);
    }

    const auto& history = engine.history<Quote>("BTC");
    ASSERT_EQ(history.size(), 2u);
    EXPECT_EQ(history.front().bid, 3);
    EXPECT_EQ(history.back().bid, 4);
}

TEST(DataEngineCache, ZeroCapacityKeepsNothingButStillPublishes) {
    Bus bus;
    Engine engine(bus, {.cache_capacity = 0});
    BusRecorder published;
    published.listen(bus, "data.*");

    EXPECT_TRUE(engine.process(Quote("BTC", 1, 1ms)));
    EXPECT_EQ(engine.last<Quote>("BTC"), nullptr);
    EXPECT_TRUE(engine.history<Quote>("BTC").empty());
    EXPECT_EQ(published.log, std::vector<std::string>{"quote:BTC:1"});
}

TEST(DataEngineCache, ComputedKeysAreSupported) {
    Bus bus;
    Engine engine(bus);
    BusRecorder published;
    published.listen(bus, Engine::topic<Bar>("BTC-1m"));

    EXPECT_TRUE(engine.process(Bar("BTC", "1m", 10, 1ms)));
    EXPECT_TRUE(engine.process(Bar("BTC", "5m", 11, 1ms)));
    EXPECT_EQ(published.log, std::vector<std::string>{"bar:BTC-1m:10"});
    ASSERT_NE(engine.last<Bar>("BTC-5m"), nullptr);
    EXPECT_EQ(engine.last<Bar>("BTC-5m")->close, 11);
}

TEST(DataEngineSequence, OlderDataIsDroppedWhenValidating) {
    Bus bus;
    Engine engine(bus, {.validate_data_sequence = true});
    BusRecorder published;
    published.listen(bus, "data.*");

    EXPECT_TRUE(engine.process(Quote("BTC", 1, 10ms)));
    EXPECT_FALSE(engine.process(Quote("BTC", 2, 5ms)));  // older: dropped
    EXPECT_TRUE(engine.process(Quote("BTC", 3, 10ms)));  // same timestamp is fine
    EXPECT_TRUE(engine.process(Quote("ETH", 4, 1ms)));   // sequences are per key
    EXPECT_TRUE(engine.process(Trade("BTC", 5, 1ms)));   // ...and per type

    EXPECT_EQ(published.log, (std::vector<std::string>{"quote:BTC:1", "quote:BTC:3", "quote:ETH:4", "trade:BTC:5"}));
    EXPECT_EQ(engine.last<Quote>("BTC")->bid, 3);
    EXPECT_EQ(engine.history<Quote>("BTC").size(), 2u);
    EXPECT_EQ(engine.data_count(), 5u);
    EXPECT_EQ(engine.dropped_count(), 1u);
}

TEST(DataEngineSequence, OutOfOrderDataIsAcceptedByDefault) {
    Bus bus;
    Engine engine(bus);
    EXPECT_TRUE(engine.process(Quote("BTC", 1, 10ms)));
    EXPECT_TRUE(engine.process(Quote("BTC", 2, 5ms)));
    EXPECT_EQ(engine.last<Quote>("BTC")->bid, 2);
    EXPECT_EQ(engine.dropped_count(), 0u);
}

// ---- Requests -----------------------------------------------------------------------------------

TEST_F(DataEngineTest, RequestIsRoutedWithItsParameters) {
    auto& client = add_client(engine, "A", "BINANCE");
    const auto id = engine.request({.type = TRADES, .key = "BTC", .start = 1ms, .end = 2ms, .limit = 10, .venue = "BINANCE"}, {});

    ASSERT_TRUE(id.has_value());
    ASSERT_EQ(client.requests.size(), 1u);
    const auto& [received_id, request] = client.requests.front();
    EXPECT_EQ(received_id, *id);
    EXPECT_EQ(request.type, TRADES);
    EXPECT_EQ(request.key, "BTC");
    EXPECT_EQ(request.start, 1ms);
    EXPECT_EQ(request.end, 2ms);
    EXPECT_EQ(request.limit, 10u);
    EXPECT_EQ(engine.pending_requests(), 1u);
    EXPECT_EQ(engine.request_count(), 1u);
}

TEST_F(DataEngineTest, ResponseRunsTheHandlerOnce) {
    auto& client = add_client(engine, "A");
    ASSERT_TRUE(engine.set_default_client("A").has_value());
    published.listen(bus, "data.*");
    std::vector<std::string> answers;
    const auto id = engine.request({.type = QUOTES, .key = "BTC"}, [&](const RequestId rid, const std::span<const Data> data) {
        answers.push_back(std::format("{}:{}", rid, data.size()));
        for (const auto& item: data) {
            answers.push_back(BusRecorder::describe(item));
        }
    });
    ASSERT_TRUE(id.has_value());

    EXPECT_TRUE(client.respond(*id, {Quote("BTC", 1, 1ms), Quote("BTC", 2, 2ms)}));
    EXPECT_EQ(answers, (std::vector<std::string>{std::format("{}:2", *id), "quote:BTC:1", "quote:BTC:2"}));
    EXPECT_EQ(engine.pending_requests(), 0u);

    EXPECT_FALSE(client.respond(*id, {})); // already answered
    EXPECT_EQ(answers.size(), 3u);
    EXPECT_EQ(engine.response_count(), 2u);
    EXPECT_TRUE(published.log.empty()); // historical data does not go to the live topics
    EXPECT_EQ(engine.last<Quote>("BTC"), nullptr);
}

TEST_F(DataEngineTest, ResponseToUnknownRequestFails) {
    EXPECT_FALSE(engine.response(12345, {}));
    EXPECT_EQ(engine.response_count(), 1u);
}

TEST_F(DataEngineTest, ClientMayAnswerBeforeRequestReturns) {
    auto& client = add_client(engine, "A");
    ASSERT_TRUE(engine.set_default_client("A").has_value());
    client.answer_immediately = std::vector<Data>{Trade("BTC", 1, 1ms)};
    std::optional<RequestId> answered;

    const auto id = engine.request({.type = TRADES, .key = "BTC"}, [&](const RequestId rid, auto) { answered = rid; });
    ASSERT_TRUE(id.has_value());
    EXPECT_EQ(answered, id);
    EXPECT_EQ(engine.pending_requests(), 0u);
}

TEST_F(DataEngineTest, RequestIdsAreUnique) {
    add_client(engine, "A");
    ASSERT_TRUE(engine.set_default_client("A").has_value());
    const auto a = engine.request({.type = QUOTES, .key = "BTC"}, {});
    const auto b = engine.request({.type = QUOTES, .key = "BTC"}, {});
    ASSERT_TRUE(a.has_value() && b.has_value());
    EXPECT_NE(*a, *b);
    EXPECT_EQ(engine.pending_requests(), 2u);
}

TEST_F(DataEngineTest, HandlerMayIssueAnotherRequest) {
    auto& client = add_client(engine, "A");
    ASSERT_TRUE(engine.set_default_client("A").has_value());
    std::optional<RequestId> follow_up;
    const auto id = engine.request({.type = QUOTES, .key = "BTC"}, [&](RequestId, auto) {
        const auto next = engine.request({.type = QUOTES, .key = "ETH"}, {});
        ASSERT_TRUE(next.has_value());
        follow_up = *next;
    });
    ASSERT_TRUE(id.has_value());

    EXPECT_TRUE(client.respond(*id, {}));
    ASSERT_TRUE(follow_up.has_value());
    EXPECT_EQ(engine.pending_requests(), 1u);
    EXPECT_EQ(client.requests.back().second.key, "ETH");
}

TEST_F(DataEngineTest, RequestWithoutRouteFails) {
    bool answered = false;
    const auto id = engine.request({.type = QUOTES, .key = "BTC"}, [&](RequestId, auto) { answered = true; });
    EXPECT_EQ(id.error(), DataEngineError::NoClient);
    EXPECT_EQ(engine.request_count(), 1u);
    EXPECT_EQ(engine.pending_requests(), 0u);
    EXPECT_FALSE(answered);
}

// ---- Long names ---------------------------------------------------------------------------------
// Client ids, venues and keys past the 14 characters a CString keeps inline are shared between the
// engine's tables, and topics past the 255 characters composed on the stack are built on the heap.

namespace {
    const std::string LONG_CLIENT = "binance-futures-market-data";
    const std::string LONG_VENUE = "BINANCE-FUTURES-USDM";
    const std::string LONG_KEY = "BTCUSDT-PERPETUAL.BINANCE-FUTURES";
    const std::string HUGE_KEY = std::string(300, 'k'); // its topic does not fit the stack buffer
}

TEST_F(DataEngineTest, LongClientIdsAndVenuesRoute) {
    auto& client = add_client(engine, LONG_CLIENT, LONG_VENUE);
    ASSERT_TRUE(engine.execute(Engine::Subscribe{.type = QUOTES, .key = scoof::CString<>(LONG_KEY), .venue = scoof::CString<>(LONG_VENUE)}).has_value());
    ASSERT_TRUE(engine.execute(Engine::Subscribe{.type = QUOTES, .key = scoof::CString<>(LONG_KEY), .client_id = scoof::CString<>(LONG_CLIENT)}).has_value());
    EXPECT_EQ(engine.subscription_count(QUOTES, LONG_KEY), 2u);
    EXPECT_EQ(client.log.back(), "subscribe:quotes:" + LONG_KEY); // told once, on the first

    const auto subscriptions = engine.subscriptions();
    ASSERT_EQ(subscriptions.size(), 1u);
    EXPECT_EQ(subscriptions[0].client_id, LONG_CLIENT);
    EXPECT_EQ(subscriptions[0].key, LONG_KEY);
    EXPECT_EQ(subscriptions[0].count, 2u);
}

TEST_F(DataEngineTest, LongVenueRoutingReplacesTheEarlierRoute) {
    add_client(engine, LONG_CLIENT);
    auto& other = add_client(engine, LONG_CLIENT + "-backup");
    ASSERT_TRUE(engine.register_venue_routing(LONG_CLIENT, LONG_VENUE).has_value());
    ASSERT_TRUE(engine.register_venue_routing(LONG_CLIENT + "-backup", LONG_VENUE).has_value());

    ASSERT_TRUE(engine.execute(Engine::Subscribe{.type = QUOTES, .key = "BTC", .venue = scoof::CString<>(LONG_VENUE)}).has_value());
    EXPECT_EQ(other.log.back(), "subscribe:quotes:BTC");
}

TEST_F(DataEngineTest, DeregisteringALongNamedClientDropsItsRoutesAndRequests) {
    auto& client = add_client(engine, LONG_CLIENT, LONG_VENUE);
    ASSERT_TRUE(engine.set_default_client(LONG_CLIENT).has_value());
    const auto id = engine.request({.type = QUOTES, .key = scoof::CString<>(LONG_KEY)}, [](RequestId, auto) {});
    ASSERT_TRUE(id.has_value());
    EXPECT_EQ(client.requests.back().second.key, LONG_KEY);
    EXPECT_EQ(engine.pending_requests(), 1u);

    const auto detached = engine.deregister_client(LONG_CLIENT);
    ASSERT_NE(detached, nullptr);
    EXPECT_EQ(engine.pending_requests(), 0u);
    EXPECT_FALSE(engine.default_client().has_value());
    EXPECT_EQ(engine.execute(Engine::Subscribe{.type = QUOTES, .key = "BTC", .venue = scoof::CString<>(LONG_VENUE)}).error(), DataEngineError::NoClient);
}

TEST_F(DataEngineTest, KeysPastTheStackTopicBufferWork) {
    auto& client = add_client(engine, "A");
    ASSERT_TRUE(engine.set_default_client("A").has_value());
    ASSERT_TRUE(engine.execute(subscribe(QUOTES, HUGE_KEY)).has_value());
    ASSERT_TRUE(engine.execute(subscribe(QUOTES, HUGE_KEY)).has_value());
    EXPECT_EQ(engine.subscription_count(QUOTES, HUGE_KEY), 2u);

    ASSERT_TRUE(engine.execute(unsubscribe(QUOTES, HUGE_KEY)).has_value());
    ASSERT_TRUE(engine.execute(unsubscribe(QUOTES, HUGE_KEY)).has_value());
    EXPECT_EQ(engine.subscription_count(QUOTES, HUGE_KEY), 0u);
    EXPECT_EQ(client.log.back(), "unsubscribe:quotes:" + HUGE_KEY);

    // Data with such a key is cached and published on its full topic.
    BusRecorder recorder;
    recorder.listen(bus, Engine::topic<Quote>(HUGE_KEY));
    ASSERT_TRUE(engine.process(Quote(HUGE_KEY, 7, 1ms)));
    EXPECT_EQ(recorder.log.size(), 1u);
    ASSERT_NE(engine.last<Quote>(HUGE_KEY), nullptr);
    EXPECT_EQ(engine.last<Quote>(HUGE_KEY)->bid, 7);
}

TEST(DataEngineTypes, TopicIsTheSameOnTheStackAndTheHeap) {
    for (const std::size_t size: {0u, 1u, 200u, 243u, 244u, 245u, 300u}) {
        const std::string key(size, 'x');
        const std::string expected = QUOTES.topic(key);
        const std::string composed = QUOTES.with_topic(key, [](const std::string_view topic) { return std::string(topic); });
        EXPECT_EQ(composed, expected) << size;
    }
}

TEST(DataEngineModel, OrderBookDeltasKeepABookUpToDate) {
    // The model's own types: deltas own their changes, which the bus and the cache copy.
    using BookEngine = scoof::DataEngine<scoof::QuoteTick, scoof::OrderBookDeltas>;
    using scoof::BookSide;
    using scoof::OrderBookDelta;
    using scoof::Price;
    using scoof::Quantity;
    const auto id = *scoof::InstrumentId::from("BTCUSDT-LINEAR.BYBIT");
    const auto deltas = [&](std::vector<OrderBookDelta> changes, const bool snapshot, const std::uint64_t sequence) {
        return *scoof::OrderBookDeltas::from(id, 1, 3, std::move(changes), snapshot, sequence, milliseconds(sequence), milliseconds(sequence));
    };

    BookEngine::Bus bus;
    BookEngine engine(bus);
    scoof::OrderBook book(id, 1, 3);
    auto subscription = bus.subscribe<scoof::OrderBookDeltas>("data.book_deltas.*", [&](const scoof::OrderBookDeltas& update) {
        ASSERT_TRUE(book.apply(update));
    });

    ASSERT_TRUE(engine.process(deltas({OrderBookDelta::add(BookSide::Bid, Price<>(1000, 1), Quantity<>(5, 3)),
                                       OrderBookDelta::add(BookSide::Ask, Price<>(1001, 1), Quantity<>(7, 3))}, true, 1)));
    ASSERT_TRUE(engine.process(deltas({OrderBookDelta::update(BookSide::Bid, Price<>(1000, 1), Quantity<>(2, 3))}, false, 2)));

    ASSERT_EQ(book.update_count(), 2u);
    EXPECT_EQ(book.size_at(BookSide::Bid, Price<>(1000, 1)), Quantity<>(2, 3));
    EXPECT_EQ(book.best_ask()->price, Price<>(1001, 1));
    const auto* last = engine.last<scoof::OrderBookDeltas>(id.value());
    ASSERT_NE(last, nullptr);
    EXPECT_EQ(last->sequence(), 2u);
    EXPECT_EQ(engine.history<scoof::OrderBookDeltas>(id.value()).front().deltas().size(), 2u);
}

TEST(DataEngineNames, NameEachValue) {
    EXPECT_EQ(to_string(ComponentState::Running), "running");
    EXPECT_EQ(std::format("{}", ComponentState::Stopped), "stopped");
    EXPECT_EQ(to_string(DataEngineError::NotSubscribed), "not subscribed");
}
