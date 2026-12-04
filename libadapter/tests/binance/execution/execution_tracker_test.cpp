#include <gtest/gtest.h>

#include <chrono>
#include <string>
#include <string_view>
#include <type_traits>
#include <variant>
#include <vector>

#include "adapter/binance/execution/ExecutionTracker.h"
#include "adapter/binance/instrument/InstrumentLoader.h"
#include "adapter/common/details/AccountBalances.h"
#include "support/binance_test_data.h"

namespace {
    namespace api = scoof::binance;
    using scoof::ClientOrderId;
    using scoof::Money;
    using scoof::OrderEvent;
    using scoof::OrderSide;
    using scoof::OrderStatus;
    using scoof::OrderType;
    using scoof::PositionSide;
    using scoof::Price;
    using scoof::Quantity;
    using scoof::adapter::binance::ExecutionTracker;
    using scoof::adapter::test::BINANCE_EXCHANGE_INFO;
    using scoof::protocol::Decimal;
    using namespace std::chrono_literals;

    constexpr auto NOW = 99ms;
    constexpr auto PERP = *scoof::InstrumentId::from("BTCUSDT-LINEAR.BINANCE");

    // BTCUSDT: prices at 0.10, of two places, sizes at 0.001 BTC.
    constexpr Quantity btc(const std::uint64_t thousandths) {
        return Quantity(thousandths, 3);
    }

    // An ORDER_TRADE_UPDATE of our buy limit order for 0.020 BTC at 65000.0, as it was accepted.
    api::OrderUpdate pushed() {
        api::OrderUpdate update;
        update.event_time = 1001ms;
        update.transaction_time = 1000ms;
        update.symbol = "BTCUSDT";
        update.client_order_id = "my1";
        update.side = api::Side::Buy;
        update.order_type = api::OrderType::Limit;
        update.original_type = api::OrderType::Limit;
        update.time_in_force = api::TimeInForce::Gtc;
        update.quantity = Decimal(20, 3);
        update.price = Decimal(650000, 1);
        update.order_id = 8886774;
        return update;
    }

    // The same, with a fill of `size` thousandths at 65000.0, maker, charged 0.13 USDT.
    api::OrderUpdate traded(const std::uint64_t trade_id, const std::int64_t size, const std::int64_t total) {
        api::OrderUpdate update = pushed();
        update.transaction_time = 2000ms;
        update.execution_type = api::ExecutionType::Trade;
        update.status = total == 20 ? api::OrderStatus::Filled : api::OrderStatus::PartiallyFilled;
        update.last_filled_quantity = Decimal(size, 3);
        update.filled_quantity = Decimal(total, 3);
        update.last_filled_price = Decimal(650000, 1);
        update.commission_asset = "USDT";
        update.commission = Decimal(13, 2);
        update.trade_time = 1999ms;
        update.trade_id = trade_id;
        update.maker = true;
        return update;
    }

    // A fill of `size` thousandths of the same order, as GET /fapi/v1/userTrades lists it.
    api::AccountTrade listed(const std::uint64_t trade_id, const std::int64_t size) {
        return {
            .symbol = "BTCUSDT",
            .id = trade_id,
            .order_id = 8886774,
            .side = api::Side::Buy,
            .price = Decimal(650000, 1),
            .quantity = Decimal(size, 3),
            .commission = Decimal(13, 2),
            .commission_asset = "USDT",
            .time = 1999ms,
            .maker = true,
        };
    }

    // The same order as the REST API answers with it, `executed` thousandths of it filled.
    api::Order answered(const api::OrderStatus status, const std::int64_t executed) {
        return {
            .order_id = 8886774,
            .symbol = "BTCUSDT",
            .status = status,
            .client_order_id = "my1",
            .price = Decimal(650000, 1),
            .quantity = Decimal(20, 3),
            .executed_quantity = Decimal(executed, 3),
            .time_in_force = api::TimeInForce::Gtc,
            .type = api::OrderType::Limit,
            .side = api::Side::Buy,
            .time = 1000ms,
            .update_time = 3000ms,
        };
    }

    api::PositionChange position_of(const std::int64_t amount, const api::PositionSide side = api::PositionSide::Both) {
        return {.symbol = "BTCUSDT", .amount = Decimal(amount, 3), .entry_price = Decimal(650000, 1), .unrealized_profit = Decimal(-15, 1),
                .margin_type = "cross", .position_side = side};
    }

    // What each of `events` is, in a word, to compare at a glance.
    std::vector<std::string> kinds(const std::vector<OrderEvent>& events) {
        std::vector<std::string> out;
        for (const auto& event: events) {
            out.push_back(std::visit(
                []<typename E>(const E&) -> std::string {
                    if constexpr (std::is_same_v<E, scoof::OrderSubmitted>) return "submitted";
                    else if constexpr (std::is_same_v<E, scoof::OrderAccepted>) return "accepted";
                    else if constexpr (std::is_same_v<E, scoof::OrderUpdated>) return "updated";
                    else if constexpr (std::is_same_v<E, scoof::OrderTriggered>) return "triggered";
                    else if constexpr (std::is_same_v<E, scoof::OrderCanceled>) return "canceled";
                    else if constexpr (std::is_same_v<E, scoof::OrderExpired>) return "expired";
                    else if constexpr (std::is_same_v<E, scoof::OrderFilled>) return "filled";
                    else return "other";
                },
                event));
        }
        return out;
    }

    using Kinds = std::vector<std::string>;

    class BinanceExecutionTrackerTest: public testing::Test {
    protected:
        BinanceExecutionTrackerTest() {
            scoof::adapter::binance::InstrumentLoader loader(
                [](std::string, scoof::adapter::FetchHandler handler) {
                    handler(scoof::https::HttpsResponse{.status = 200, .body = std::string(BINANCE_EXCHANGE_INFO)});
                },
                instruments, currencies);
            loader.load([](auto outcome) { EXPECT_TRUE(outcome); });
        }

        // Our buy limit order for 0.020 BTC at 65000.0.
        void track_mine() {
            const auto& spec = scoof::spec_of(*instruments.find(PERP));
            ASSERT_TRUE(tracker.track(*scoof::Order::from(
                spec, {.client_order_id = id("my1"), .side = OrderSide::Buy, .type = OrderType::Limit, .quantity = btc(20), .price = Price(6500000, 2)}, 1ms)));
        }

        static ClientOrderId id(const std::string_view value) {
            return *ClientOrderId::from(value);
        }

        scoof::Instruments instruments;
        scoof::Currencies currencies;
        ExecutionTracker tracker{instruments, currencies};
    };
}

TEST_F(BinanceExecutionTrackerTest, OurOrderMovesThroughItsLife) {
    track_mine();
    EXPECT_EQ(kinds(tracker.on_order(pushed(), NOW)), (Kinds{"submitted", "accepted"}));
    const auto* order = tracker.order(id("my1"));
    ASSERT_NE(order, nullptr);
    EXPECT_EQ(order->status(), OrderStatus::Accepted);
    EXPECT_EQ(order->venue_order_id()->value(), "8886774");

    // The push of a trade is the fill too.
    const auto events = tracker.on_order(traded(1234, 10, 10), NOW);
    ASSERT_EQ(kinds(events), (Kinds{"filled"}));
    const auto& fill = std::get<scoof::OrderFilled>(events[0]);
    EXPECT_EQ(fill.instrument_id, PERP);
    EXPECT_EQ(fill.trade_id.value(), "1234");
    EXPECT_EQ(fill.last_quantity, btc(10));
    EXPECT_EQ(fill.last_price, Price(650000, 1));
    EXPECT_EQ(fill.liquidity_side, scoof::LiquiditySide::Maker);
    EXPECT_EQ(fill.commission, Money(13, 2));
    EXPECT_EQ(fill.commission_currency.symbol(), "USDT");
    EXPECT_EQ(fill.ts_venue, 1999ms);
    EXPECT_EQ(fill.ts_local, NOW);
    EXPECT_EQ(order->status(), OrderStatus::PartiallyFilled);

    EXPECT_EQ(kinds(tracker.on_order(traded(1235, 10, 20), NOW)), (Kinds{"filled"}));
    EXPECT_EQ(order->status(), OrderStatus::Filled);
    const auto* position = tracker.position(PERP);
    ASSERT_NE(position, nullptr);
    EXPECT_EQ(position->side(), PositionSide::Long);
    EXPECT_EQ(position->quantity(), btc(20));
    EXPECT_EQ(position->average_open_price(), Price(650000, 1));
    EXPECT_EQ(tracker.stats().refused, 0u);
    EXPECT_EQ(tracker.forget_closed(), 1u);
}

TEST_F(BinanceExecutionTrackerTest, AnOrderPlacedElsewhereGoesByItsOrderIdWhenItHasNoClientId) {
    api::OrderUpdate update = pushed();
    update.client_order_id.clear();
    update.side = api::Side::Sell;
    update.time_in_force = api::TimeInForce::Gtx;
    EXPECT_EQ(kinds(tracker.on_order(update, NOW)), (Kinds{"submitted", "accepted"}));
    const auto* order = tracker.order(id("8886774"));
    ASSERT_NE(order, nullptr);
    EXPECT_EQ(order->side(), OrderSide::Sell);
    EXPECT_EQ(order->type(), OrderType::Limit);
    EXPECT_TRUE(order->post_only());
    EXPECT_EQ(order->quantity(), btc(20));
}

TEST_F(BinanceExecutionTrackerTest, AnAmendmentUpdatesTheOrder) {
    track_mine();
    static_cast<void>(tracker.on_order(pushed(), NOW));
    api::OrderUpdate amended = pushed();
    amended.execution_type = api::ExecutionType::Amendment;
    amended.price = Decimal(649900, 1);
    amended.quantity = Decimal(30, 3);
    EXPECT_EQ(kinds(tracker.on_order(amended, NOW)), (Kinds{"updated"}));
    const auto* order = tracker.order(id("my1"));
    EXPECT_EQ(order->quantity(), btc(30));
    EXPECT_EQ(order->price(), Price(649900, 1));
}

TEST_F(BinanceExecutionTrackerTest, CancelsAndExpiriesCloseTheOrder) {
    track_mine();
    static_cast<void>(tracker.on_order(pushed(), NOW));
    static_cast<void>(tracker.on_order(traded(1234, 10, 10), NOW));
    api::OrderUpdate canceled = pushed();
    canceled.execution_type = api::ExecutionType::Canceled;
    canceled.status = api::OrderStatus::Canceled;
    canceled.filled_quantity = Decimal(10, 3);
    EXPECT_EQ(kinds(tracker.on_order(canceled, NOW)), (Kinds{"canceled"}));
    EXPECT_EQ(tracker.order(id("my1"))->status(), OrderStatus::Canceled);
    EXPECT_EQ(tracker.order(id("my1"))->filled_quantity(), btc(10));

    // A post-only order that would have taken expires.
    api::OrderUpdate expired = pushed();
    expired.client_order_id = "my2";
    expired.order_id = 2;
    expired.time_in_force = api::TimeInForce::Gtx;
    static_cast<void>(tracker.on_order(expired, NOW));
    expired.execution_type = api::ExecutionType::Expired;
    expired.status = api::OrderStatus::Expired;
    EXPECT_EQ(kinds(tracker.on_order(expired, NOW)), (Kinds{"expired"}));
    EXPECT_EQ(tracker.order(id("my2"))->status(), OrderStatus::Expired);
}

TEST_F(BinanceExecutionTrackerTest, APushSentTwiceCountsOnce) {
    track_mine();
    static_cast<void>(tracker.on_order(pushed(), NOW));
    ASSERT_EQ(tracker.on_order(traded(1234, 10, 10), NOW).size(), 1u);
    EXPECT_TRUE(tracker.on_order(traded(1234, 10, 10), NOW).empty());
    EXPECT_EQ(tracker.position(PERP)->quantity(), btc(10));
}

TEST_F(BinanceExecutionTrackerTest, AStopTriggersWhenItBecomesTheOrderItPlaces) {
    api::OrderUpdate stop = pushed();
    stop.client_order_id = "stop1";
    stop.order_type = api::OrderType::StopMarket;
    stop.original_type = api::OrderType::StopMarket;
    stop.price = Decimal(0, 0);
    stop.stop_price = Decimal(660000, 1);
    EXPECT_EQ(kinds(tracker.on_order(stop, NOW)), (Kinds{"submitted", "accepted"}));
    const auto* order = tracker.order(id("stop1"));
    ASSERT_NE(order, nullptr);
    EXPECT_EQ(order->type(), OrderType::StopMarket);
    EXPECT_EQ(order->trigger_price(), Price(660000, 1));

    // Triggered, it is a market order, its original type the stop it was.
    stop.order_type = api::OrderType::Market;
    EXPECT_EQ(kinds(tracker.on_order(stop, NOW)), (Kinds{"triggered"}));
    EXPECT_EQ(order->status(), OrderStatus::Triggered);
    EXPECT_TRUE(tracker.on_order(stop, NOW).empty());
}

TEST_F(BinanceExecutionTrackerTest, AStopThatFillsAtOnceTriggersBeforeItsFill) {
    api::OrderUpdate stop = pushed();
    stop.client_order_id = "stop1";
    stop.order_type = api::OrderType::StopMarket;
    stop.original_type = api::OrderType::StopMarket;
    stop.price = Decimal(0, 0);
    stop.stop_price = Decimal(660000, 1);
    static_cast<void>(tracker.on_order(stop, NOW));

    api::OrderUpdate fill = traded(1234, 20, 20);
    fill.client_order_id = "stop1";
    fill.order_type = api::OrderType::StopMarket; // as if the push of the trigger was missed
    fill.original_type = api::OrderType::StopMarket;
    fill.price = Decimal(0, 0);
    fill.stop_price = Decimal(660000, 1);
    fill.maker = false;
    EXPECT_EQ(kinds(tracker.on_order(fill, NOW)), (Kinds{"triggered", "filled"}));
    EXPECT_EQ(tracker.order(id("stop1"))->status(), OrderStatus::Filled);
}

TEST_F(BinanceExecutionTrackerTest, OrdersNotOfOneWayModeAreSkipped) {
    api::OrderUpdate hedged = pushed();
    hedged.client_order_id.clear();
    hedged.position_side = api::PositionSide::Long;
    EXPECT_TRUE(tracker.on_order(hedged, NOW).empty());
    EXPECT_EQ(tracker.tracked(), 0u);
    EXPECT_EQ(tracker.stats().skipped, 1u);
}

TEST_F(BinanceExecutionTrackerTest, AFillTheOrderRefusesStillMovesThePositionAndIsHandedOn) {
    track_mine();
    static_cast<void>(tracker.on_order(pushed(), NOW));
    // 0.030 of an order of 0.020: more than the order holds, but traded all the same, so the
    // engine's position must take it as the tracker's does.
    const auto events = tracker.on_order(traded(1234, 30, 30), NOW);
    EXPECT_EQ(kinds(events), (Kinds{"filled"}));
    EXPECT_EQ(tracker.position(PERP)->quantity(), btc(30));
    EXPECT_EQ(tracker.stats().refused, 1u);

    // And so is one REST lists, too large as well.
    EXPECT_EQ(kinds(tracker.on_trade(listed(1235, 30), id("my1"), NOW)), (Kinds{"filled"}));
    EXPECT_EQ(tracker.position(PERP)->quantity(), btc(60));
    EXPECT_EQ(tracker.stats().refused, 2u);
}

TEST_F(BinanceExecutionTrackerTest, FillsListedByRestFillWhatTheStreamMissed) {
    track_mine();
    static_cast<void>(tracker.on_order(pushed(), NOW));

    // The order canceled with 0.010 filled, its fill not yet seen: the close waits for it.
    EXPECT_TRUE(tracker.on_order(answered(api::OrderStatus::Canceled, 10), NOW).empty());
    EXPECT_EQ(tracker.order(id("my1"))->status(), OrderStatus::Accepted);

    const auto events = tracker.on_trade(listed(1234, 10), id("my1"), NOW);
    ASSERT_EQ(kinds(events), (Kinds{"filled", "canceled"}));
    const auto& fill = std::get<scoof::OrderFilled>(events[0]);
    EXPECT_EQ(fill.trade_id.value(), "1234");
    EXPECT_EQ(fill.commission, Money(13, 2));
    EXPECT_EQ(tracker.order(id("my1"))->status(), OrderStatus::Canceled);
    EXPECT_EQ(tracker.position(PERP)->quantity(), btc(10));

    // A fill already had is not had again.
    EXPECT_TRUE(tracker.on_trade(listed(1234, 10), id("my1"), NOW).empty());
    EXPECT_EQ(tracker.position(PERP)->quantity(), btc(10));
}

TEST_F(BinanceExecutionTrackerTest, AnOrderAnsweredByRestIsAcceptedAndAmended) {
    track_mine();
    api::Order order = answered(api::OrderStatus::New, 0);
    order.price = Decimal(649000, 1);
    EXPECT_EQ(kinds(tracker.on_order(order, NOW)), (Kinds{"submitted", "accepted", "updated"}));
    EXPECT_EQ(tracker.order(id("my1"))->price(), Price(649000, 1));
}

TEST_F(BinanceExecutionTrackerTest, PositionsAreOneWay) {
    const auto snapshot = tracker.on_position(position_of(-3), scoof::VenueTime(5000ms), NOW);
    ASSERT_TRUE(snapshot);
    EXPECT_EQ(snapshot->instrument_id, PERP);
    EXPECT_EQ(snapshot->side, PositionSide::Short);
    EXPECT_EQ(snapshot->quantity, btc(3));
    EXPECT_EQ(snapshot->entry_price, Price(650000, 1));
    EXPECT_EQ(snapshot->unrealized_pnl, Money(-15, 1));
    EXPECT_EQ(snapshot->ts_venue, scoof::VenueTime(5000ms));
    ASSERT_NE(tracker.position(PERP), nullptr);
    EXPECT_EQ(tracker.position(PERP)->quantity(), btc(3));

    EXPECT_FALSE(tracker.on_position(position_of(3, api::PositionSide::Long), scoof::VenueTime(5000ms), NOW));

    const api::PositionRisk risk{.symbol = "BTCUSDT", .amount = Decimal(0, 0), .entry_price = Decimal(0, 0), .mark_price = Decimal(651000, 1)};
    const auto flat = tracker.on_position(risk, NOW);
    ASSERT_TRUE(flat);
    EXPECT_EQ(flat->side, PositionSide::Flat);
    EXPECT_EQ(flat->mark_price, Price(651000, 1));
    EXPECT_FALSE(flat->ts_venue);
}

TEST_F(BinanceExecutionTrackerTest, BalancesAreOfTheCurrenciesKnown) {
    const scoof::Currency* usdt = currencies.find("USDT");
    ASSERT_NE(usdt, nullptr);
    const std::vector<api::BalanceChange> changes{{.asset = "USDT", .wallet_balance = Decimal(12262412345678, 8)}, {.asset = "XYZ", .wallet_balance = Decimal(1, 0)}};
    const auto balances = tracker.on_balances(changes);
    ASSERT_EQ(balances.size(), 1u);
    EXPECT_EQ(balances[0].currency(), *usdt);
    EXPECT_EQ(balances[0].total(), *scoof::adapter::details::amount_at(Decimal(12262412345678, 8), usdt->precision()));
    EXPECT_EQ(balances[0].locked().raw(), 0);

    const std::vector<api::AssetBalance> assets{{.asset = "USDT", .balance = Decimal(100, 0)}};
    const auto listed_balances = tracker.on_balances(assets);
    ASSERT_EQ(listed_balances.size(), 1u);
    EXPECT_EQ(listed_balances[0].total(), *rescale(Money(100, 0), usdt->precision()));
}

TEST_F(BinanceExecutionTrackerTest, FundingIsAppliedToThePositionItWasOf) {
    const api::Income paid{.symbol = "BTCUSDT", .income_type = "FUNDING_FEE", .income = Decimal(-5, 1), .asset = "USDT", .time = 8000ms, .tran_id = 7};
    // No position kept here: nothing to apply it to.
    EXPECT_FALSE(tracker.on_funding(paid, NOW));

    ASSERT_TRUE(tracker.on_position(position_of(3), scoof::VenueTime(5000ms), NOW));
    const auto payment = tracker.on_funding(paid, NOW);
    ASSERT_TRUE(payment);
    EXPECT_EQ(payment->instrument_id, PERP);
    EXPECT_EQ(payment->amount, Money(-5, 1));
    EXPECT_EQ(payment->currency.symbol(), "USDT");
    EXPECT_EQ(payment->ts_venue, scoof::VenueTime(8000ms));

    const api::Income other{.symbol = "BTCUSDT", .income_type = "COMMISSION", .income = Decimal(-1, 1), .asset = "USDT"};
    EXPECT_FALSE(tracker.on_funding(other, NOW));
}
