#include <gtest/gtest.h>

#include <chrono>
#include <cstdint>
#include <format>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "engine/execution/ExecutionEngine.h"
#include "engine/execution/ExecutionEngineError.h"
#include "engine/execution/PreTradeCheck.h"
#include "engine/time/ManualClock.h"
#include "support/execution_support.h"

namespace {
    using scoof::ExecutionEngine;
    using scoof::ExecutionEngineError;
    using scoof::Order;
    using scoof::OrderEvent;
    using scoof::OrderListener;
    using scoof::OrderStatus;
    using scoof::Position;
    using scoof::Quantity;
    using scoof::test::accepted;
    using scoof::test::canceled;
    using scoof::test::filled;
    using scoof::test::limit_buy;
    using scoof::test::ScriptedClient;
    using namespace std::chrono_literals;

    // Allows what `allow` says, and tells what it was asked as "submit <id> for <owner>".
    class ScriptedCheck final: public scoof::PreTradeCheck {
    public:
        bool allow_submit(const Order& order, const std::string_view owner) override {
            asked.push_back(std::format("submit {} for {}", order.client_order_id().value(), owner));
            return allow;
        }

        bool allow_modify(const Order& order, const scoof::ModifyOrder& /*command*/) override {
            asked.push_back(std::format("modify {}", order.client_order_id().value()));
            return allow;
        }

        bool allow = true;
        std::vector<std::string> asked;
    };

    class ExecutionEngineTest: public testing::Test {
    protected:
        void SetUp() override {
            auto made = std::make_unique<ScriptedClient>("BYBIT", "BYBIT", log);
            bybit = made.get();
            ASSERT_TRUE(engine.register_client(std::move(made)));
            ASSERT_TRUE(engine.start());
        }

        // What `owner`'s listener hears, as "<id> <event>" and "position <quantity>".
        ExecutionEngine::Listening record(const std::string_view owner, std::vector<std::string>& heard) {
            return engine.listen(owner, OrderListener{
                .on_event = [&heard](const Order& order, const OrderEvent& event) {
                    heard.push_back(std::format("{} {}", order.client_order_id().value(), scoof::test::name(event)));
                },
                .on_position = [&heard](const Position& position) { heard.push_back(std::format("position {}", position.quantity().raw())); },
            });
        }

        scoof::ManualClock clock{100ms};
        scoof::Instruments instruments = scoof::test::instruments();
        ExecutionEngine engine{instruments, clock};
        std::vector<std::string> log;
        ScriptedClient* bybit = nullptr;
    };
}

TEST_F(ExecutionEngineTest, RoutesOrdersByVenueAndTellsTheirOwnerWhatBecomesOfThem) {
    std::vector<std::string> heard;
    auto listening = record("alpha", heard);
    ASSERT_TRUE(engine.submit(limit_buy(instruments, "o1", 1000, 650000), "alpha"));
    EXPECT_EQ(log, (std::vector<std::string>{"submit o1"}));
    EXPECT_EQ(engine.order(*scoof::ClientOrderId::from("o1"))->status(), OrderStatus::Submitted);
    EXPECT_EQ(engine.owner(*scoof::ClientOrderId::from("o1")), "alpha");

    ASSERT_TRUE(bybit->report(accepted("o1")));
    ASSERT_TRUE(bybit->report(filled("o1", "t1", 400, 650000)));
    ASSERT_TRUE(bybit->report(filled("o1", "t2", 600, 649990)));
    EXPECT_EQ(heard, (std::vector<std::string>{"o1 submitted", "o1 accepted", "o1 filled", "position 400", "o1 filled", "position 1000"}));

    const Order* order = engine.order(*scoof::ClientOrderId::from("o1"));
    EXPECT_EQ(order->status(), OrderStatus::Filled);
    EXPECT_TRUE(engine.open_orders().empty());
    const Position* position = engine.position(scoof::test::btc_perpetual());
    ASSERT_NE(position, nullptr);
    EXPECT_EQ(position->quantity(), Quantity<>(1000, 3));
    EXPECT_EQ(engine.stats().orders, 1u);
    EXPECT_EQ(engine.stats().events, 4u); // the submit's own among them
}

TEST_F(ExecutionEngineTest, RefusesWhatItCannotTake) {
    ASSERT_TRUE(engine.submit(limit_buy(instruments, "o1", 1000, 650000), "alpha"));
    EXPECT_EQ(engine.submit(limit_buy(instruments, "o1", 1000, 650000), "alpha").error(), ExecutionEngineError::DuplicateOrder);
    EXPECT_EQ(engine.submit(limit_buy(instruments, "o2", 1000, 650000), "alpha", "OKX").error(), ExecutionEngineError::NoClient);
    EXPECT_EQ(engine.order(*scoof::ClientOrderId::from("o2")), nullptr); // not kept

    EXPECT_EQ(engine.modify({.client_order_id = *scoof::ClientOrderId::from("o1")}).error(), ExecutionEngineError::NothingToModify);
    EXPECT_EQ(engine.cancel(*scoof::ClientOrderId::from("nope")).error(), ExecutionEngineError::UnknownOrder);
    ASSERT_TRUE(bybit->report(accepted("o1")));
    ASSERT_TRUE(bybit->report(canceled("o1")));
    EXPECT_EQ(engine.cancel(*scoof::ClientOrderId::from("o1")).error(), ExecutionEngineError::OrderClosed);

    ASSERT_TRUE(engine.stop());
    EXPECT_EQ(engine.submit(limit_buy(instruments, "o3", 1000, 650000), "alpha").error(), ExecutionEngineError::InvalidState);
    EXPECT_EQ(log, (std::vector<std::string>{"submit o1"}));
}

TEST_F(ExecutionEngineTest, ModifyAndCancelGoToTheClientThatHasTheOrder) {
    std::vector<std::string> sim_log;
    ASSERT_TRUE(engine.register_client(std::make_unique<ScriptedClient>("SIM", "SIM", sim_log)));
    ASSERT_TRUE(engine.submit(limit_buy(instruments, "o1", 1000, 650000), "alpha", "SIM"));
    ASSERT_TRUE(engine.modify({.client_order_id = *scoof::ClientOrderId::from("o1"), .price = scoof::Price<>(649000, 1)}));
    ASSERT_TRUE(engine.cancel(*scoof::ClientOrderId::from("o1")));
    EXPECT_EQ(sim_log, (std::vector<std::string>{"submit o1", "modify o1", "cancel o1"}));
    EXPECT_TRUE(log.empty());
}

TEST_F(ExecutionEngineTest, RegistrationSaysWhyItFailed) {
    std::vector<std::string> other_log;
    EXPECT_EQ(engine.register_client(nullptr).error(), ExecutionEngineError::NoClient);
    EXPECT_EQ(engine.register_client(std::make_unique<ScriptedClient>("BYBIT", "OKX", other_log)).error(), ExecutionEngineError::DuplicateClient);
    EXPECT_EQ(engine.register_venue_routing("NONE", "OKX").error(), ExecutionEngineError::NoClient);
    EXPECT_EQ(engine.set_default_client("NONE").error(), ExecutionEngineError::NoClient);
    EXPECT_TRUE(engine.register_venue_routing("BYBIT", "OKX"));
    EXPECT_TRUE(engine.set_default_client("BYBIT"));
}

TEST_F(ExecutionEngineTest, AClientMayAnswerFromInsideSubmit) {
    std::vector<std::string> heard;
    auto listening = record("alpha", heard);
    bybit->on_submit = [&](const Order& order) { bybit->report(accepted(order.client_order_id().value())); };
    ASSERT_TRUE(engine.submit(limit_buy(instruments, "o1", 1000, 650000), "alpha"));
    EXPECT_EQ(heard, (std::vector<std::string>{"o1 submitted", "o1 accepted"}));
    EXPECT_EQ(engine.order(*scoof::ClientOrderId::from("o1"))->status(), OrderStatus::Accepted);
}

TEST_F(ExecutionEngineTest, AFillReportedTwiceMovesThePositionOnce) {
    ASSERT_TRUE(engine.submit(limit_buy(instruments, "o1", 1000, 650000), "alpha"));
    ASSERT_TRUE(bybit->report(accepted("o1")));
    ASSERT_TRUE(bybit->report(filled("o1", "t1", 400, 650000)));
    EXPECT_FALSE(bybit->report(filled("o1", "t1", 400, 650000)));
    EXPECT_EQ(engine.position(scoof::test::btc_perpetual())->quantity(), Quantity<>(400, 3));
    EXPECT_EQ(engine.stats().refused, 1u);
}

TEST_F(ExecutionEngineTest, EventsOfOrdersNotKnownHereAreCounted) {
    EXPECT_FALSE(bybit->report(accepted("elsewhere")));
    EXPECT_EQ(engine.stats().unknown, 1u);
}

TEST_F(ExecutionEngineTest, SnapshotsSeedPositionsAndAreCheckedAgainstThem) {
    std::vector<std::string> positions;
    auto all = engine.listen_all({.on_position = [&](const Position& position) { positions.push_back(std::format("{}", position.quantity().raw())); }});
    const scoof::PositionSnapshot snapshot{.instrument_id = scoof::test::btc_perpetual(), .side = scoof::PositionSide::Long, .quantity = Quantity<>(2000, 3),
                                           .entry_price = scoof::Price<>(600000, 1), .ts_event = 5ms, .ts_init = 5ms};
    ASSERT_TRUE(bybit->report(snapshot));
    EXPECT_EQ(positions, (std::vector<std::string>{"2000"}));
    EXPECT_EQ(engine.position(scoof::test::btc_perpetual())->quantity(), Quantity<>(2000, 3));

    auto other = snapshot;
    other.quantity = Quantity<>(3000, 3);
    ASSERT_TRUE(bybit->report(other));
    EXPECT_EQ(engine.stats().position_mismatches, 1u);
    EXPECT_EQ(engine.position(scoof::test::btc_perpetual())->quantity(), Quantity<>(2000, 3)); // kept: only checked
}

TEST_F(ExecutionEngineTest, FundingIsKeptByThePositionAndToldToEveryListener) {
    const scoof::FundingPayment paid{.instrument_id = scoof::test::btc_perpetual(), .currency = *scoof::Currency::from(8, "USDT"),
                                     .amount = scoof::Money<>(-130, 2), .rate = scoof::Rate<>(1, 4), .mark_price = scoof::Price<>(650000, 1),
                                     .ts_event = 8h, .ts_init = 8h};
    EXPECT_FALSE(bybit->report(paid)); // no position held here yet
    EXPECT_EQ(engine.stats().untracked, 1u);

    std::vector<std::string> alpha;
    auto alpha_listening = record("alpha", alpha);
    ASSERT_TRUE(engine.submit(limit_buy(instruments, "a1", 2000, 650000), "alpha"));
    ASSERT_TRUE(bybit->report(accepted("a1")));
    ASSERT_TRUE(bybit->report(filled("a1", "t1", 2000, 650000)));
    alpha.clear();

    // Funding is no one order's, but alpha's listener hears of the position all the same.
    ASSERT_TRUE(bybit->report(paid));
    EXPECT_EQ(alpha, (std::vector<std::string>{"position 2000"}));
    const Position* position = engine.position(scoof::test::btc_perpetual());
    EXPECT_EQ(position->funding(), scoof::Money<>(-130, 2));
    EXPECT_EQ(position->quantity(), Quantity<>(2000, 3));
    EXPECT_EQ(engine.stats().funding_payments, 1u);
}

TEST_F(ExecutionEngineTest, ListenersHearTheirOwnersOrdersAndMayLeaveMidway) {
    std::vector<std::string> alpha;
    std::vector<std::string> beta;
    std::vector<std::string> all;
    auto alpha_listening = record("alpha", alpha);
    ExecutionEngine::Listening beta_listening;
    beta_listening = engine.listen("beta", {.on_event = [&](const Order& order, const OrderEvent& event) {
        beta.push_back(std::format("{} {}", order.client_order_id().value(), scoof::test::name(event)));
        beta_listening.end(); // from inside its own call
    }});
    auto all_listening = engine.listen_all({.on_event = [&](const Order& order, const OrderEvent&) { all.emplace_back(order.client_order_id().value()); }});

    ASSERT_TRUE(engine.submit(limit_buy(instruments, "a1", 1000, 650000), "alpha"));
    ASSERT_TRUE(engine.submit(limit_buy(instruments, "b1", 1000, 650000), "beta"));
    ASSERT_TRUE(bybit->report(accepted("b1")));
    EXPECT_EQ(alpha, (std::vector<std::string>{"a1 submitted"}));
    EXPECT_EQ(beta, (std::vector<std::string>{"b1 submitted"}));
    EXPECT_EQ(all, (std::vector<std::string>{"a1", "b1", "b1"}));
}

TEST_F(ExecutionEngineTest, ClosedOrdersMayBeForgotten) {
    ASSERT_TRUE(engine.submit(limit_buy(instruments, "o1", 1000, 650000), "alpha"));
    ASSERT_TRUE(engine.submit(limit_buy(instruments, "o2", 1000, 650000), "alpha"));
    ASSERT_TRUE(bybit->report(accepted("o1")));
    ASSERT_TRUE(bybit->report(canceled("o1")));
    EXPECT_EQ(engine.forget_closed(), 1u);
    EXPECT_EQ(engine.order(*scoof::ClientOrderId::from("o1")), nullptr);
    ASSERT_EQ(engine.open_orders("alpha").size(), 1u);
    EXPECT_EQ(engine.open_orders("alpha").front()->client_order_id().value(), "o2");
}

TEST_F(ExecutionEngineTest, APreTradeCheckVetsSubmitsAndModifiesButNeverCancels) {
    std::vector<std::string> heard;
    auto listening = record("alpha", heard);
    ScriptedCheck check;
    engine.set_pre_trade_check(&check);
    ASSERT_TRUE(engine.submit(limit_buy(instruments, "o1", 1000, 650000), "alpha"));
    ASSERT_TRUE(bybit->report(accepted("o1")));

    check.allow = false;
    EXPECT_EQ(engine.submit(limit_buy(instruments, "o2", 1000, 650000), "alpha").error(), ExecutionEngineError::RiskDenied);
    EXPECT_EQ(engine.order(*scoof::ClientOrderId::from("o2")), nullptr); // not kept, and nobody told
    EXPECT_EQ(engine.modify({.client_order_id = *scoof::ClientOrderId::from("o1"), .price = scoof::Price<>(649000, 1)}).error(), ExecutionEngineError::RiskDenied);
    ASSERT_TRUE(engine.cancel(*scoof::ClientOrderId::from("o1")));
    // Asked only of what it could take: not of a duplicate.
    EXPECT_EQ(engine.submit(limit_buy(instruments, "o1", 1000, 650000), "alpha").error(), ExecutionEngineError::DuplicateOrder);

    EXPECT_EQ(check.asked, (std::vector<std::string>{"submit o1 for alpha", "submit o2 for alpha", "modify o1"}));
    EXPECT_EQ(log, (std::vector<std::string>{"submit o1", "cancel o1"}));
    EXPECT_EQ(heard, (std::vector<std::string>{"o1 submitted", "o1 accepted"}));
    EXPECT_EQ(engine.stats().orders, 1u);

    engine.set_pre_trade_check(nullptr);
    ASSERT_TRUE(engine.submit(limit_buy(instruments, "o2", 1000, 650000), "alpha"));
}

TEST(ExecutionEngineNames, NameEachError) {
    EXPECT_EQ(to_string(scoof::ExecutionEngineError::UnknownInstrument), "unknown instrument");
    EXPECT_EQ(to_string(scoof::ExecutionEngineError::RiskDenied), "denied by the risk engine");
    for (std::uint8_t i = 0; i <= static_cast<std::uint8_t>(scoof::ExecutionEngineError::RiskDenied); ++i) {
        EXPECT_NE(to_string(static_cast<scoof::ExecutionEngineError>(i)), "?") << int{i};
    }
}
