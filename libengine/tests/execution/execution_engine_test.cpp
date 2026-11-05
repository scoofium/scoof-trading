#include <gtest/gtest.h>

#include <chrono>
#include <cstdint>
#include <format>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "engine/execution/ExecutionEngine.h"
#include "engine/execution/ExecutionEngineError.h"
#include "engine/execution/PreTradeCheck.h"
#include "engine/time/ManualClock.h"
#include "model/account/AccountBalance.h"
#include "model/instrument/CurrencyPair.h"
#include "model/order/OrderParams.h"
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

TEST_F(ExecutionEngineTest, ASubmissionHasOurTimeAndNoneOfTheVenues) {
    std::optional<scoof::OrderSubmitted> submitted;
    auto listening = engine.listen_all({.on_event = [&](const Order&, const OrderEvent& event) {
        if (const auto* made = std::get_if<scoof::OrderSubmitted>(&event)) {
            submitted = *made;
        }
    }});
    ASSERT_TRUE(engine.submit(limit_buy(instruments, "a1", 2000, 650000), "alpha"));
    ASSERT_TRUE(submitted);
    EXPECT_FALSE(submitted->ts_venue);
    EXPECT_EQ(submitted->ts_local, 100ms);
}

TEST_F(ExecutionEngineTest, EventsOfOrdersNotKnownHereAreCounted) {
    EXPECT_FALSE(bybit->report(accepted("elsewhere")));
    EXPECT_EQ(engine.stats().unknown, 1u);
}

TEST_F(ExecutionEngineTest, SnapshotsSeedPositionsAndAreCheckedAgainstThem) {
    std::vector<std::string> positions;
    auto all = engine.listen_all({.on_position = [&](const Position& position) { positions.push_back(std::format("{}", position.quantity().raw())); }});
    const scoof::PositionSnapshot snapshot{.instrument_id = scoof::test::btc_perpetual(), .side = scoof::PositionSide::Long, .quantity = Quantity<>(2000, 3),
                                           .entry_price = scoof::Price<>(600000, 1), .ts_venue = 5ms, .ts_local = 5ms};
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
                                     .ts_venue = 8h, .ts_local = 8h};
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

namespace {
    // A spot pair, at prices of 0.1 and sizes of 0.000001 BTC, whose buys are charged in BTC.
    constexpr std::string_view BTC_SPOT = "BTCUSDT-SPOT.BYBIT";

    const scoof::Currency& btc() {
        static const scoof::Currency currency = *scoof::Currency::from(8, "BTC");
        return currency;
    }

    scoof::Instrument spot_pair(const std::string_view id, const scoof::Currency& quote) {
        const auto spec = *scoof::InstrumentSpec::from(*scoof::InstrumentId::from(id), scoof::Price<>(1, 1), Quantity<>(1, 6), Quantity<>(1, 6));
        return *scoof::CurrencyPair::from(spec, btc(), quote);
    }

    // `total` hundred-millionths of BTC, of which `locked` are in orders.
    scoof::AccountBalance btc_balance(const std::int64_t total, const std::int64_t locked = 0) {
        return *scoof::AccountBalance::from_total_locked(btc(), scoof::Money<>(total, 8), scoof::Money<>(locked, 8));
    }

    Order spot_buy(const scoof::Instruments& registry, const std::string_view id, const std::uint64_t quantity) {
        return *Order::from(spec_of(*registry.find(BTC_SPOT)),
                            scoof::OrderParams{.client_order_id = *scoof::ClientOrderId::from(id), .side = scoof::OrderSide::Buy, .type = scoof::OrderType::Market,
                                               .quantity = Quantity<>(quantity, 6), .time_in_force = scoof::TimeInForce::ImmediateOrCancel},
                            0ms);
    }

    // A buy of `quantity` millionths at 65000.0, charged `fee` hundred-millionths of BTC.
    OrderEvent spot_filled(const std::string_view id, const std::uint64_t quantity, const std::int64_t fee) {
        auto event = std::get<scoof::OrderFilled>(filled(id, "t1", 1, 650000));
        event.instrument_id = *scoof::InstrumentId::from(BTC_SPOT);
        event.last_quantity = Quantity<>(quantity, 6);
        event.commission = scoof::Money<>(fee, 8);
        event.commission_currency = btc();
        return event;
    }

    class SpotBalancesTest: public ExecutionEngineTest {
    protected:
        void SetUp() override {
            ExecutionEngineTest::SetUp();
            instruments.add(spot_pair(BTC_SPOT, scoof::test::usdt()));
            engine.set_reference_prices([this](const scoof::InstrumentId& /*instrument*/) { return price; });
        }

        const Position* spot() const {
            return engine.position(*scoof::InstrumentId::from(BTC_SPOT));
        }

        std::optional<scoof::Price<>> price = scoof::Price<>(650000, 1);
    };
}

TEST_F(SpotBalancesTest, ABaseBalanceSeedsThePairsPositionAtTheReferencePrice) {
    std::vector<std::string> positions;
    auto all = engine.listen_all({.on_position = [&](const Position& position) { positions.push_back(std::format("{}", position.quantity().raw())); }});
    const auto usdt = *scoof::AccountBalance::from_total_locked(scoof::test::usdt(), scoof::Money<>(100'00000000, 8), scoof::Money<>(0, 8));
    // 0.0245754 BTC, some of it locked in a sell: all of it is held, but the last 0.0000004 is dust.
    const std::vector balances{btc_balance(2457540, 1000000), usdt};
    ASSERT_TRUE(bybit->report(balances));

    ASSERT_NE(spot(), nullptr);
    EXPECT_EQ(spot()->side(), scoof::PositionSide::Long);
    EXPECT_EQ(spot()->quantity(), Quantity<>(24575, 6));
    EXPECT_EQ(spot()->average_open_price(), scoof::Price<>(650000, 1));
    EXPECT_EQ(spot()->held(), btc());
    EXPECT_EQ(positions, (std::vector<std::string>{"24575"}));
    ASSERT_NE(engine.balance("BYBIT", "USDT"), nullptr);
    EXPECT_EQ(*engine.balance("BYBIT", "USDT"), usdt);
    EXPECT_EQ(engine.balance("BYBIT", "BTC")->locked(), scoof::Money<>(1000000, 8));
    EXPECT_EQ(engine.position(scoof::test::btc_perpetual()), nullptr) << "a contract's position is not a balance";
}

TEST_F(SpotBalancesTest, WithNoPriceToSeedAtItWaitsForTheNextBalance) {
    price.reset();
    const std::vector balances{btc_balance(100000000)};
    EXPECT_FALSE(bybit->report(balances));
    EXPECT_EQ(spot(), nullptr);
    EXPECT_EQ(engine.stats().untracked, 1u);

    // Holding nothing needs no price.
    const std::vector none{btc_balance(0)};
    ASSERT_TRUE(bybit->report(none));
    ASSERT_NE(spot(), nullptr);
    EXPECT_FALSE(spot()->is_open());
}

TEST_F(SpotBalancesTest, FillsAreCheckedAgainstTheBalanceButNotWhileAnOrderIsOpen) {
    const std::vector none{btc_balance(0)};
    ASSERT_TRUE(bybit->report(none));

    ASSERT_TRUE(engine.submit(spot_buy(instruments, "s1", 1000000), "alpha"));
    ASSERT_TRUE(bybit->report(accepted("s1")));
    // The balance may come before the fill that moved it, while the order is still open.
    const std::vector early{btc_balance(99900000)};
    ASSERT_TRUE(bybit->report(early));
    EXPECT_EQ(engine.stats().position_mismatches, 0u);

    // Bought 1 BTC, less a fee of 0.001 BTC: 0.999 held, as the balance says.
    ASSERT_TRUE(bybit->report(spot_filled("s1", 1000000, 100000)));
    EXPECT_EQ(spot()->quantity(), Quantity<>(999000, 6));
    ASSERT_TRUE(bybit->report(early));
    EXPECT_EQ(engine.stats().position_mismatches, 0u);

    const std::vector more{btc_balance(100000000)};
    ASSERT_TRUE(bybit->report(more));
    EXPECT_EQ(engine.stats().position_mismatches, 1u);
    EXPECT_EQ(spot()->quantity(), Quantity<>(999000, 6)); // kept: only checked
}

TEST_F(SpotBalancesTest, ACoinTwoPairsHaveTellsNeitherPosition) {
    instruments.add(spot_pair("BTCUSDC-SPOT.BYBIT", *scoof::Currency::from(8, "USDC")));
    const std::vector balances{btc_balance(100000000)};
    EXPECT_FALSE(bybit->report(balances));
    EXPECT_EQ(spot(), nullptr);
    EXPECT_EQ(engine.stats().untracked, 1u);
    ASSERT_NE(engine.balance("BYBIT", "BTC"), nullptr) << "kept all the same";
}

TEST_F(SpotBalancesTest, ABalanceBelowZeroIsBorrowedAndTellsNoPosition) {
    const std::vector balances{btc_balance(-100000000)};
    EXPECT_FALSE(bybit->report(balances));
    EXPECT_EQ(spot(), nullptr);
    EXPECT_EQ(engine.stats().untracked, 1u);
}

TEST_F(SpotBalancesTest, ResetForgetsTheBalancesButNotTheReserves) {
    ASSERT_TRUE(engine.set_reserve("BYBIT", "BTC", scoof::Money<>(5, 1)));
    const std::vector balances{btc_balance(0)};
    ASSERT_TRUE(bybit->report(balances));
    ASSERT_TRUE(engine.stop());
    ASSERT_TRUE(engine.reset());
    EXPECT_EQ(engine.balance("BYBIT", "BTC"), nullptr);
    EXPECT_EQ(engine.reserve("BYBIT", "BTC"), scoof::Money<>(5, 1));
}

TEST_F(SpotBalancesTest, AReserveIsKeptOutOfThePosition) {
    // 0.5 BTC of the account's 1.2 are not the strategies'.
    ASSERT_TRUE(engine.set_reserve("BYBIT", "BTC", scoof::Money<>(5, 1)));
    EXPECT_FALSE(engine.set_reserve("BYBIT", "BTC", scoof::Money<>(-1, 1)));
    EXPECT_EQ(engine.reserve("BYBIT", "BTC"), scoof::Money<>(5, 1));
    EXPECT_EQ(engine.reserve("OKX", "BTC"), std::nullopt);

    const std::vector balances{btc_balance(120000000)};
    ASSERT_TRUE(bybit->report(balances));
    EXPECT_EQ(spot()->quantity(), Quantity<>(700000, 6));
    EXPECT_EQ(engine.balance("BYBIT", "BTC")->total(), scoof::Money<>(120000000, 8)) << "the balance is kept as reported";

    // Less than the reserve: the strategies hold none of it.
    const std::vector less{btc_balance(30000000)};
    ASSERT_TRUE(bybit->report(less));
    EXPECT_EQ(engine.stats().position_mismatches, 1u);
}

TEST_F(SpotBalancesTest, AllOfABalanceUnderTheReserveIsFlat) {
    ASSERT_TRUE(engine.set_reserve("BYBIT", "BTC", scoof::Money<>(5, 1)));
    price.reset(); // flat needs none
    const std::vector balances{btc_balance(30000000)};
    ASSERT_TRUE(bybit->report(balances));
    ASSERT_NE(spot(), nullptr);
    EXPECT_FALSE(spot()->is_open());
}

TEST_F(SpotBalancesTest, AVenuesBalanceTellsOnlyOfItsOwnPairs) {
    // OKX's pair of BTC is not Bybit's to tell, nor does it make Bybit's BTC shared.
    instruments.add(spot_pair("BTC-USDT.OKX", scoof::test::usdt()));
    const std::vector balances{btc_balance(100000000)};
    ASSERT_TRUE(bybit->report(balances));
    EXPECT_EQ(spot()->quantity(), Quantity<>(1000000, 6));
    EXPECT_EQ(engine.position(*scoof::InstrumentId::from("BTC-USDT.OKX")), nullptr);
    EXPECT_EQ(engine.balance("OKX", "BTC"), nullptr);
}

TEST(ExecutionEngineNames, NameEachError) {
    EXPECT_EQ(to_string(scoof::ExecutionEngineError::UnknownInstrument), "unknown instrument");
    EXPECT_EQ(to_string(scoof::ExecutionEngineError::RiskDenied), "denied by the risk engine");
    for (std::uint8_t i = 0; i <= static_cast<std::uint8_t>(scoof::ExecutionEngineError::RiskDenied); ++i) {
        EXPECT_NE(to_string(static_cast<scoof::ExecutionEngineError>(i)), "?") << int{i};
    }
}
