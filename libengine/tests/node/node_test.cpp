// Tests for Node: that it starts the engines and the strategies in its three steps, in order
// only and each once the clients before it are ready, stops what had started, and wires the
// risk engine in when configured.

#include <gtest/gtest.h>

#include <chrono>
#include <cstdint>
#include <format>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "engine/data/ComponentState.h"
#include "engine/node/Node.h"
#include "engine/node/NodeStage.h"
#include "engine/node/VenueErrc.h"
#include "engine/risk/RiskConfig.h"
#include "engine/risk/RiskDenial.h"
#include "engine/time/ManualClock.h"
#include "model/tick/QuoteTick.h"
#include "model/tick/TradeTick.h"
#include "support/execution_support.h"

namespace {
    using scoof::ComponentState;
    using scoof::NodeStage;
    using scoof::QuoteTick;
    using scoof::TradeTick;
    using Node = scoof::Node<QuoteTick, TradeTick>;
    using namespace std::chrono_literals;

    // A venue's market data client, ready when the test says.
    class FeedClient final: public Node::Engine::Client {
    public:
        FeedClient():
            Node::Engine::Client("FEED", "BYBIT") {}

        void start() override {}
        void stop() override {}
        void reset() override {}
        void subscribe(Node::Engine::DataType, std::string_view) override {}
        void unsubscribe(Node::Engine::DataType, std::string_view) override {}
        void request(scoof::DataRequestId, const Node::Engine::DataRequest&) override {}
    };

    // Writes down when it starts and stops.
    class Recorder final: public Node::Strategy {
    public:
        Recorder(const Node::Context context, std::vector<std::string>& log):
            Strategy("recorder", context),
            _log(log) {}

    protected:
        void on_start() override {
            _log.emplace_back("start");
        }

        void on_stop() override {
            _log.emplace_back("stop");
        }

    private:
        std::vector<std::string>& _log;
    };
}

TEST(NodeTest, StartsInItsThreeStepsAndStopsThemAll) {
    scoof::ManualClock clock;
    Node node(clock);
    std::vector<std::string> log;
    node.add_strategy(std::make_unique<Recorder>(node.context(), log));
    EXPECT_EQ(node.stage(), NodeStage::Stopped);

    ASSERT_TRUE(node.start_data());
    EXPECT_EQ(node.stage(), NodeStage::Data);
    EXPECT_EQ(node.data().state(), ComponentState::Running);
    EXPECT_NE(node.execution().state(), ComponentState::Running);

    ASSERT_TRUE(node.start_execution());
    EXPECT_EQ(node.stage(), NodeStage::Execution);
    EXPECT_EQ(node.execution().state(), ComponentState::Running);
    EXPECT_TRUE(log.empty());

    ASSERT_TRUE(node.start_strategies());
    EXPECT_EQ(node.stage(), NodeStage::Strategies);
    EXPECT_EQ(log, std::vector<std::string>{"start"});

    EXPECT_TRUE(node.stop());
    EXPECT_EQ(node.stage(), NodeStage::Stopped);
    EXPECT_EQ(log, (std::vector<std::string>{"start", "stop"}));
    EXPECT_EQ(node.data().state(), ComponentState::Stopped);
    EXPECT_EQ(node.execution().state(), ComponentState::Stopped);
    EXPECT_FALSE(node.stop());
}

TEST(NodeTest, AStepOutOfOrderStartsNothing) {
    scoof::ManualClock clock;
    Node node(clock);
    std::vector<std::string> log;
    node.add_strategy(std::make_unique<Recorder>(node.context(), log));

    EXPECT_FALSE(node.start_execution());
    EXPECT_FALSE(node.start_strategies());
    EXPECT_FALSE(node.stop());
    EXPECT_EQ(node.stage(), NodeStage::Stopped);
    EXPECT_NE(node.execution().state(), ComponentState::Running);

    ASSERT_TRUE(node.start_data());
    EXPECT_FALSE(node.start_data());
    EXPECT_FALSE(node.start_strategies());
    EXPECT_TRUE(log.empty());
}

TEST(NodeTest, StoppedPartWayItStopsOnlyWhatHadStartedAndStartsAgain) {
    scoof::ManualClock clock;
    Node node(clock);
    std::vector<std::string> log;
    node.add_strategy(std::make_unique<Recorder>(node.context(), log));

    // The execution engine never started, which stopping it would report as a failure.
    ASSERT_TRUE(node.start_data());
    EXPECT_TRUE(node.stop());
    EXPECT_TRUE(log.empty());
    EXPECT_EQ(node.data().state(), ComponentState::Stopped);

    ASSERT_TRUE(node.start_data());
    ASSERT_TRUE(node.start_execution());
    ASSERT_TRUE(node.start_strategies());
    EXPECT_EQ(log, std::vector<std::string>{"start"});
}

TEST(NodeTest, TheRiskEngineIsThereOnlyWhenConfigured) {
    scoof::ManualClock clock;
    Node plain(clock);
    EXPECT_EQ(plain.risk(), nullptr);

    Node guarded(clock, {.risk = scoof::RiskConfig{}});
    EXPECT_NE(guarded.risk(), nullptr);
}

TEST(NodeTest, TheRiskEnginesReferenceIsTheQuotesExactMid) {
    // Held to the reference price itself, an order at the bid or the ask is off it by half a
    // tick: the mid of 100.0 and 100.1 is 100.05, not either of them rounded.
    scoof::ManualClock clock;
    Node node(clock, {.risk = scoof::RiskConfig{.max_price_deviation_bps = 0}}, scoof::test::instruments());
    const auto quote = QuoteTick::from(scoof::test::btc_perpetual(), scoof::Price<>(1000, 1), scoof::Price<>(1001, 1), scoof::Quantity<>(1, 3), scoof::Quantity<>(1, 3), 1ms, 1ms);
    ASSERT_TRUE(quote);
    ASSERT_TRUE(node.data().process(*quote));

    const auto at_bid = scoof::test::limit_buy(node.instruments(), "at-bid", 1, 1000);
    EXPECT_FALSE(node.risk()->allow_submit(at_bid, "test"));
    EXPECT_EQ(node.risk()->last_denial(), scoof::RiskDenial::PriceBand);
    const auto at_ask = scoof::test::limit_buy(node.instruments(), "at-ask", 1, 1001);
    EXPECT_FALSE(node.risk()->allow_submit(at_ask, "test"));
    EXPECT_EQ(node.risk()->last_denial(), scoof::RiskDenial::PriceBand);
}

TEST(NodeTest, StrategiesWorkOnItsOwnEnginesAndTheInstrumentsGiven) {
    scoof::ManualClock clock(5ms);
    Node node(clock, {}, scoof::test::instruments());

    const Node::Context context = node.context();
    EXPECT_EQ(&context.data, &node.data());
    EXPECT_EQ(&context.bus, &node.bus());
    EXPECT_EQ(&context.execution, &node.execution());
    EXPECT_EQ(&context.instruments, &node.instruments());
    EXPECT_EQ(context.clock.now(), 5ms);
    EXPECT_NE(node.instruments().find(scoof::test::BTC_PERPETUAL), nullptr);
}

TEST(NodeTest, EachStepWaitsForTheClientsOfTheOneBefore) {
    scoof::ManualClock clock;
    Node node(clock);
    std::vector<std::string> log;
    bool feed_ready = false;
    bool venue_ready = false;
    ASSERT_NE(node.add_data_client(std::make_unique<FeedClient>(), [&] { return feed_ready; }), nullptr);
    ASSERT_NE(node.add_execution_client(std::make_unique<scoof::test::ScriptedClient>("EXEC", "BYBIT", log), [&] { return venue_ready; }), nullptr);
    node.add_strategy(std::make_unique<Recorder>(node.context(), log));
    EXPECT_EQ(node.clients_awaited(), 2u);

    ASSERT_TRUE(node.start_data());
    EXPECT_FALSE(node.start_execution());
    EXPECT_EQ(node.stage(), NodeStage::Data);
    EXPECT_EQ(node.clients_ready(), 0u);

    // The execution client counts only once started, ready or not.
    venue_ready = true;
    EXPECT_EQ(node.clients_ready(), 0u);
    venue_ready = false;

    feed_ready = true;
    EXPECT_EQ(node.clients_ready(), 1u);
    ASSERT_TRUE(node.start_execution());
    EXPECT_FALSE(node.start_strategies());
    EXPECT_TRUE(log.empty());

    venue_ready = true;
    EXPECT_EQ(node.clients_ready(), 2u);
    ASSERT_TRUE(node.start_strategies());
    EXPECT_EQ(log, std::vector<std::string>{"start"});
}

TEST(NodeTest, AClientWithNoReadinessIsNotWaitedFor) {
    scoof::ManualClock clock;
    Node node(clock);
    std::vector<std::string> log;
    ASSERT_NE(node.add_data_client(std::make_unique<FeedClient>()), nullptr);
    ASSERT_NE(node.add_execution_client(std::make_unique<scoof::test::ScriptedClient>("EXEC", "BYBIT", log)), nullptr);
    EXPECT_EQ(node.clients_awaited(), 0u);

    // A second client of an id is refused, and not waited for either.
    EXPECT_EQ(node.add_data_client(std::make_unique<FeedClient>(), [] { return false; }), nullptr);
    EXPECT_EQ(node.clients_awaited(), 0u);

    ASSERT_TRUE(node.start_data());
    ASSERT_TRUE(node.start_execution());
    ASSERT_TRUE(node.start_strategies());
}

TEST(NodeNames, NameEachValue) {
    EXPECT_EQ(to_string(scoof::NodeStage::Execution), "execution");
    EXPECT_EQ(std::format("{}", scoof::NodeStage::Strategies), "strategies");
    EXPECT_EQ(to_string(scoof::VenueErrc::already_attached), "already attached");
    for (std::uint8_t i = 0; i <= static_cast<std::uint8_t>(scoof::VenueErrc::client_refused); ++i) {
        EXPECT_NE(to_string(static_cast<scoof::VenueErrc>(i)), "?") << int{i};
    }
}
