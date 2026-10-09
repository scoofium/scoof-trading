// Tests for LiveNode: that it starts the engines, and the strategies only once every client is
// ready, with clients standing in for a venue's.

#include <gtest/gtest.h>

#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "QuoteTick.h"
#include "TradeTick.h"
#include "common/LiveNode.h"
#include "common/adapter_test_utils.h"
#include "data/DataClient.h"
#include "execution/ExecutionEngine.h"
#include "io/IOContext.h"

namespace {
    using scoof::QuoteTick;
    using scoof::TradeTick;
    using Node = scoof::adapter::LiveNode<QuoteTick, TradeTick>;
    using scoof::adapter::test::run_for;
    using scoof::adapter::test::run_until;
    using namespace std::chrono_literals;

    // A feed whose readiness the test sets.
    struct FakeFeed final {
        bool is_ready = false;

        [[nodiscard]]
        bool ready() const noexcept {
            return is_ready;
        }

        [[nodiscard]]
        bool connected() const noexcept {
            return is_ready;
        }
    };

    class FakeDataClient final: public scoof::DataClient<QuoteTick, TradeTick> {
    public:
        FakeDataClient():
            DataClient("FAKE", "FAKE") {}

        void start() override {
            started = true;
        }

        void stop() override {
            started = false;
        }

        void reset() override {}
        void subscribe(scoof::DataType<QuoteTick, TradeTick>, std::string_view) override {}
        void unsubscribe(scoof::DataType<QuoteTick, TradeTick>, std::string_view) override {}

        void request(const scoof::DataRequestId id, const scoof::RequestData<QuoteTick, TradeTick>&) override {
            if (!handle_response(id, {})) {
                ADD_FAILURE() << "the engine refused an answer";
            }
        }

        [[nodiscard]]
        const FakeFeed& feed() const noexcept {
            return _feed;
        }

        FakeFeed& fake_feed() noexcept {
            return _feed;
        }

        bool started = false;

    private:
        FakeFeed _feed;
    };

    class FakeExecutionClient final: public scoof::ExecutionClient {
    public:
        FakeExecutionClient():
            ExecutionClient("FAKE", "FAKE") {}

        void start() override {
            started = true;
        }

        void stop() override {
            started = false;
        }

        void reset() override {}
        void submit(const scoof::Order&) override {}
        void modify(const scoof::Order&, const scoof::ModifyOrder&) override {}
        void cancel(const scoof::Order&) override {}

        [[nodiscard]]
        const FakeFeed& feed() const noexcept {
            return _feed;
        }

        FakeFeed& fake_feed() noexcept {
            return _feed;
        }

        bool started = false;

    private:
        FakeFeed _feed;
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

TEST(LiveNodeTest, StrategiesStartOnceEveryClientIsReady) {
    const scoof::io::IOContext context;
    Node node(context, {.ready_poll = 1ms});
    FakeDataClient* data = node.add_data_client(std::make_unique<FakeDataClient>());
    FakeExecutionClient* execution = node.add_execution_client(std::make_unique<FakeExecutionClient>());
    ASSERT_NE(data, nullptr);
    ASSERT_NE(execution, nullptr);
    std::vector<std::string> log;
    node.add_strategy(std::make_unique<Recorder>(node.context(), log));

    bool ready = false;
    ASSERT_TRUE(node.start([&] { ready = true; }));
    EXPECT_FALSE(node.start()); // once
    EXPECT_TRUE(data->started);
    EXPECT_TRUE(execution->started);
    EXPECT_EQ(node.clients_awaited(), 2u);

    // Not until both are.
    data->fake_feed().is_ready = true;
    run_for(context, 20ms);
    EXPECT_FALSE(node.running());
    EXPECT_EQ(node.clients_ready(), 1u);
    EXPECT_TRUE(log.empty());

    execution->fake_feed().is_ready = true;
    ASSERT_TRUE(run_until(context, [&] { return ready; }));
    EXPECT_TRUE(node.running());
    EXPECT_EQ(log, std::vector<std::string>{"start"});

    EXPECT_TRUE(node.stop());
    EXPECT_FALSE(node.stop());
    EXPECT_FALSE(node.running());
    EXPECT_FALSE(data->started);
    EXPECT_FALSE(execution->started);
    EXPECT_EQ(log, (std::vector<std::string>{"start", "stop"}));
}

TEST(LiveNodeTest, StoppedWhileWaitingTheStrategiesNeverStart) {
    const scoof::io::IOContext context;
    Node node(context, {.ready_poll = 1ms});
    FakeDataClient* data = node.add_data_client(std::make_unique<FakeDataClient>());
    std::vector<std::string> log;
    node.add_strategy(std::make_unique<Recorder>(node.context(), log));

    ASSERT_TRUE(node.start());
    EXPECT_TRUE(node.stop());
    data->fake_feed().is_ready = true;
    run_for(context, 20ms);
    EXPECT_FALSE(node.running());
    EXPECT_TRUE(log.empty());
}

TEST(LiveNodeTest, AClientMaySayItsOwnReadinessOrNone) {
    const scoof::io::IOContext context;
    Node node(context, {.ready_poll = 1ms});
    bool ready = false;
    ASSERT_NE(node.add_data_client(std::make_unique<FakeDataClient>(), [&] { return ready; }), nullptr);
    // A second client of the same id is refused, and not waited for.
    EXPECT_EQ(node.add_data_client(std::make_unique<FakeDataClient>()), nullptr);
    EXPECT_EQ(node.clients_awaited(), 1u);

    ASSERT_TRUE(node.start());
    run_for(context, 20ms);
    EXPECT_FALSE(node.running());
    ready = true;
    ASSERT_TRUE(run_until(context, [&] { return node.running(); }));
    EXPECT_TRUE(node.stop());
}
