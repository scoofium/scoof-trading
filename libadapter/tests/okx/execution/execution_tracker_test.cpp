#include <gtest/gtest.h>

#include <chrono>
#include <format>
#include <string>
#include <string_view>
#include <type_traits>
#include <variant>
#include <vector>

#include "adapter/okx/execution/ExecutionTracker.h"
#include "adapter/okx/instrument/InstrumentLoader.h"
#include "adapter/okx/protocol/Endpoints.h"
#include "adapter/okx/protocol/parser/WSParser.h"
#include "support/okx_test_data.h"

namespace {
    namespace api = scoof::okx;
    namespace data = scoof::adapter::okx::test;
    using scoof::ClientOrderId;
    using scoof::Money;
    using scoof::OrderEvent;
    using scoof::OrderSide;
    using scoof::OrderStatus;
    using scoof::OrderType;
    using scoof::PositionSide;
    using scoof::Price;
    using scoof::Quantity;
    using scoof::adapter::okx::ExecutionTracker;
    using namespace std::chrono_literals;

    constexpr auto NOW = 99ms;
    constexpr auto SWAP = *scoof::InstrumentId::from("BTC-USDT-SWAP.OKX");
    constexpr auto SPOT = *scoof::InstrumentId::from("BTC-USDT.OKX");

    // BTC-USDT-SWAP: prices at 0.1, sizes at 0.001 BTC, a tenth of a contract of 0.01 BTC.
    constexpr Quantity btc(const std::uint64_t thousandths) {
        return Quantity(thousandths, 3);
    }

    // The fields of a push of channel "orders" the tests vary; the rest as OKX sends them.
    struct OkxOrder final {
        std::string inst_type = "SWAP";
        std::string inst_id = "BTC-USDT-SWAP";
        std::string ord_id = "venue-1";
        std::string cl_ord_id = "my1";
        std::string price = "65000.0";
        std::string size = "2";
        std::string type = "limit";
        std::string side = "buy";
        std::string state = "live";
        std::string trade_id = "";
        std::string fill_price = "";
        std::string fill_size = "0";
        std::string fill_fee = "0";
        std::string fill_fee_ccy = "";
        std::string exec_type = "";
        std::string acc_fill = "0";
        long long updated = 1000;
    };

    struct OkxPosition final {
        std::string pos = "3";
        std::string pos_side = "net";
        std::string avg_price = "65000.5";
    };

    api::Order parse(const OkxOrder& o) {
        const auto json = std::format(
            R"({{"arg":{{"channel":"orders","instType":"ANY"}},"data":[{{"instType":"{}","instId":"{}","ordId":"{}","clOrdId":"{}","px":"{}","sz":"{}",
            "ordType":"{}","side":"{}","posSide":"{}","tdMode":"{}","fillPx":"{}","tradeId":"{}","fillSz":"{}","fillTime":"{}","fillFee":"{}",
            "fillFeeCcy":"{}","execType":"{}","accFillSz":"{}","avgPx":"","state":"{}","lever":"","feeCcy":"","fee":"","pnl":"0",
            "uTime":"{}","cTime":"500","reduceOnly":"false"}}]}})",
            o.inst_type, o.inst_id, o.ord_id, o.cl_ord_id, o.price, o.size, o.type, o.side, o.inst_type == "SPOT" ? "" : "net",
            o.inst_type == "SPOT" ? "cash" : "cross", o.fill_price, o.trade_id, o.fill_size, o.trade_id.empty() ? "" : "2000", o.fill_fee, o.fill_fee_ccy,
            o.exec_type, o.acc_fill, o.state, o.updated);
        api::WSParser parser;
        const auto message = parser.parse(json);
        EXPECT_TRUE(message) << json;
        return std::get<api::OrderUpdate>(*message).data.at(0);
    }

    // A fill of `contracts` at 65000.0, maker, charged 0.0325 USDT.
    OkxOrder filled(const std::string& trade, const std::string& contracts, const std::string& total, const std::string& state) {
        return {.state = state, .trade_id = trade, .fill_price = "65000.0", .fill_size = contracts, .fill_fee = "-0.0325", .fill_fee_ccy = "USDT",
                .exec_type = "M", .acc_fill = total, .updated = 2000};
    }

    api::Position parse(const OkxPosition& p) {
        const auto json = std::format(
            R"({{"arg":{{"channel":"positions","instType":"ANY"}},"data":[{{"adl":"1","availPos":"","avgPx":"{}","cTime":"1","ccy":"USDT",
            "imr":"","instId":"BTC-USDT-SWAP","instType":"SWAP","interest":"0","last":"65000","lever":"10","liab":"","liqPx":"",
            "markPx":"65100.0","margin":"","mgnMode":"cross","mgnRatio":"","mmr":"","notionalUsd":"","pos":"{}","posCcy":"","posId":"1",
            "posSide":"{}","uTime":"3000","upl":"0.3","uplRatio":""}}]}})",
            p.avg_price, p.pos, p.pos_side);
        api::WSParser parser;
        const auto message = parser.parse(json);
        EXPECT_TRUE(message) << json;
        return std::get<api::PositionUpdate>(*message).data.at(0);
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
                    else if constexpr (std::is_same_v<E, scoof::OrderCanceled>) return "canceled";
                    else if constexpr (std::is_same_v<E, scoof::OrderFilled>) return "filled";
                    else return "other";
                },
                event));
        }
        return out;
    }

    using Kinds = std::vector<std::string>;

    class OkxExecutionTrackerTest: public testing::Test {
    protected:
        OkxExecutionTrackerTest() {
            const auto answer = [](const std::string& target) -> std::string_view {
                return target == api::instruments_target(api::InstType::Spot) ? data::SPOT_INSTRUMENTS : data::SWAP_INSTRUMENTS;
            };
            scoof::adapter::okx::InstrumentLoader loader(
                [&](std::string target, scoof::adapter::FetchHandler handler) {
                    handler(scoof::https::HttpsResponse{.status = 200, .body = std::string(answer(target))});
                },
                instruments, currencies);
            const std::array types{api::InstType::Spot, api::InstType::Swap};
            loader.load(types, [](auto outcome) { EXPECT_TRUE(outcome); });
        }

        // Our buy limit order for 0.020 BTC, 2 contracts, at 65000.0.
        void track_mine() {
            const auto& spec = scoof::spec_of(*instruments.find(SWAP));
            ASSERT_TRUE(tracker.track(*scoof::Order::from(
                spec, {.client_order_id = id("my1"), .side = OrderSide::Buy, .type = OrderType::Limit, .quantity = btc(20), .price = Price(650000, 1)}, 1ms)));
        }

        static ClientOrderId id(const std::string_view value) {
            return *ClientOrderId::from(value);
        }

        scoof::Instruments instruments;
        scoof::Currencies currencies;
        ExecutionTracker tracker{instruments, currencies};
    };
}

TEST_F(OkxExecutionTrackerTest, AnAccountIsTheBalancesOfTheCurrenciesKnown) {
    const scoof::Currency* btc = currencies.find("BTC");
    ASSERT_NE(btc, nullptr);
    scoof::okx::Account account;
    scoof::okx::Balance held;
    held.ccy = "BTC";
    held.cash_balance = scoof::protocol::Decimal(245754, 7);
    held.frozen_balance = scoof::protocol::Decimal(1, 2);
    account.details.push_back(held);
    scoof::okx::Balance unknown; // no instrument has it
    unknown.ccy = "XYZ";
    unknown.cash_balance = scoof::protocol::Decimal(1, 0);
    account.details.push_back(unknown);
    const auto balances = tracker.on_account(account);
    ASSERT_EQ(balances.size(), 1u);
    EXPECT_EQ(balances[0].currency(), *btc);
    EXPECT_EQ(balances[0].total(), *rescale(Money(245754, 7), btc->precision()));
    EXPECT_EQ(balances[0].locked(), *rescale(Money(1, 2), btc->precision()));
}

TEST_F(OkxExecutionTrackerTest, OurOrderMovesThroughItsLife) {
    track_mine();
    EXPECT_EQ(kinds(tracker.on_order(parse(OkxOrder{}), NOW)), (Kinds{"submitted", "accepted"}));
    const auto* order = tracker.order(id("my1"));
    ASSERT_NE(order, nullptr);
    EXPECT_EQ(order->status(), OrderStatus::Accepted);
    EXPECT_EQ(order->venue_order_id()->value(), "venue-1");

    // The push that reports a fill carries it.
    const auto events = tracker.on_order(parse(filled("t1", "1", "1", "partially_filled")), NOW);
    ASSERT_EQ(kinds(events), (Kinds{"filled"}));
    const auto& fill = std::get<scoof::OrderFilled>(events[0]);
    EXPECT_EQ(fill.instrument_id, SWAP);
    EXPECT_EQ(fill.trade_id.value(), "t1");
    EXPECT_EQ(fill.last_quantity, btc(10)); // 1 contract of 0.01 BTC
    EXPECT_EQ(fill.last_price, Price(650000, 1));
    EXPECT_EQ(fill.liquidity_side, scoof::LiquiditySide::Maker);
    EXPECT_EQ(fill.commission, Money(325, 4)); // OKX's -0.0325, charged
    EXPECT_EQ(fill.commission_currency.symbol(), "USDT");
    EXPECT_EQ(fill.ts_venue, 2000ms);
    EXPECT_EQ(order->status(), OrderStatus::PartiallyFilled);

    EXPECT_EQ(kinds(tracker.on_order(parse(filled("t2", "1", "2", "filled")), NOW)), (Kinds{"filled"}));
    EXPECT_EQ(order->status(), OrderStatus::Filled);
    const auto* position = tracker.position(SWAP);
    ASSERT_NE(position, nullptr);
    EXPECT_EQ(position->side(), PositionSide::Long);
    EXPECT_EQ(position->quantity(), btc(20));
    EXPECT_EQ(position->average_open_price(), Price(650000, 1));
    EXPECT_EQ(tracker.stats().refused, 0u);
    EXPECT_EQ(tracker.forget_closed(), 1u);
}

TEST_F(OkxExecutionTrackerTest, AnOrderPlacedElsewhereIsTrackedFromItsFirstPush) {
    EXPECT_EQ(kinds(tracker.on_order(parse(OkxOrder{.ord_id = "venue-9", .cl_ord_id = "", .type = "post_only", .side = "sell"}), NOW)),
              (Kinds{"submitted", "accepted"}));
    const auto* order = tracker.order(id("venue-9"));
    ASSERT_NE(order, nullptr);
    EXPECT_EQ(order->side(), OrderSide::Sell);
    EXPECT_EQ(order->type(), OrderType::Limit);
    EXPECT_TRUE(order->post_only());
    EXPECT_EQ(order->quantity(), btc(20));
    EXPECT_EQ(order->ts_local(), 500ms);

    static_cast<void>(tracker.on_order(parse(OkxOrder{.ord_id = "venue-10", .cl_ord_id = "", .type = "ioc"}), NOW));
    const auto* ioc = tracker.order(id("venue-10"));
    ASSERT_NE(ioc, nullptr);
    EXPECT_EQ(ioc->time_in_force(), scoof::TimeInForce::ImmediateOrCancel);
}

TEST_F(OkxExecutionTrackerTest, AnAmendmentUpdatesTheOrder) {
    track_mine();
    static_cast<void>(tracker.on_order(parse(OkxOrder{}), NOW));
    EXPECT_EQ(kinds(tracker.on_order(parse(OkxOrder{.price = "64990.0", .size = "3"}), NOW)), (Kinds{"updated"}));
    const auto* order = tracker.order(id("my1"));
    EXPECT_EQ(order->quantity(), btc(30));
    EXPECT_EQ(order->price(), Price(649900, 1));
    EXPECT_TRUE(tracker.on_order(parse(OkxOrder{.price = "64990.0", .size = "3"}), NOW).empty());
}

TEST_F(OkxExecutionTrackerTest, CancelsCloseTheOrder) {
    track_mine();
    static_cast<void>(tracker.on_order(parse(OkxOrder{}), NOW));
    static_cast<void>(tracker.on_order(parse(filled("t1", "1", "1", "partially_filled")), NOW));
    auto canceled = filled("", "0", "1", "canceled");
    canceled.fill_fee = "0";
    EXPECT_EQ(kinds(tracker.on_order(parse(canceled), NOW)), (Kinds{"canceled"}));
    EXPECT_EQ(tracker.order(id("my1"))->status(), OrderStatus::Canceled);
    EXPECT_EQ(tracker.order(id("my1"))->filled_quantity(), btc(10));
}

TEST_F(OkxExecutionTrackerTest, APushSentTwiceCountsOnce) {
    track_mine();
    static_cast<void>(tracker.on_order(parse(OkxOrder{}), NOW));
    ASSERT_EQ(tracker.on_order(parse(filled("t1", "1", "1", "partially_filled")), NOW).size(), 1u);
    EXPECT_TRUE(tracker.on_order(parse(filled("t1", "1", "1", "partially_filled")), NOW).empty());
    EXPECT_EQ(tracker.position(SWAP)->quantity(), btc(10));
}

TEST_F(OkxExecutionTrackerTest, AFillTheOrderRefusesStillMovesThePositionAndIsHandedOn) {
    track_mine();
    static_cast<void>(tracker.on_order(parse(OkxOrder{}), NOW));
    // 3 contracts of an order of 2: more than the order holds, but traded all the same, so the
    // engine's position must take it as the tracker's does.
    const auto events = tracker.on_order(parse(filled("t1", "3", "3", "filled")), NOW);
    EXPECT_EQ(kinds(events), (Kinds{"filled"}));
    EXPECT_EQ(tracker.position(SWAP)->quantity(), btc(30));
    EXPECT_EQ(tracker.stats().refused, 1u);
}

TEST_F(OkxExecutionTrackerTest, SpotFeesAreInTheCurrencyOkxNames) {
    const auto events = tracker.on_order(parse(OkxOrder{.inst_type = "SPOT", .inst_id = "BTC-USDT", .cl_ord_id = "", .size = "0.001", .state = "filled",
                                                        .trade_id = "s1", .fill_price = "65000.0", .fill_size = "0.001", .fill_fee = "-0.000001",
                                                        .fill_fee_ccy = "BTC", .exec_type = "T", .acc_fill = "0.001"}),
                                         NOW);
    ASSERT_EQ(kinds(events), (Kinds{"submitted", "accepted", "filled"}));
    const auto& fill = std::get<scoof::OrderFilled>(events[2]);
    EXPECT_EQ(fill.instrument_id, SPOT);
    EXPECT_EQ(fill.last_quantity, Quantity(100000, 8)); // spot is sized as OKX sizes it
    EXPECT_EQ(fill.commission, Money(1, 6));
    EXPECT_EQ(fill.commission_currency.symbol(), "BTC");
    EXPECT_EQ(fill.liquidity_side, scoof::LiquiditySide::Taker);
}

TEST_F(OkxExecutionTrackerTest, WhatTheModelCannotHoldIsSkipped) {
    // A spot market buy, which OKX sizes in USDT.
    EXPECT_TRUE(tracker.on_order(parse(OkxOrder{.inst_type = "SPOT", .inst_id = "BTC-USDT", .cl_ord_id = "", .price = "", .size = "100", .type = "market"}), NOW).empty());
    // An instrument not loaded.
    EXPECT_TRUE(tracker.on_order(parse(OkxOrder{.inst_id = "ETH-USDT-SWAP"}), NOW).empty());
    // Half a lot of contracts.
    EXPECT_TRUE(tracker.on_order(parse(OkxOrder{.cl_ord_id = "", .size = "0.05"}), NOW).empty());
    EXPECT_EQ(tracker.stats().skipped, 3u);
    EXPECT_EQ(tracker.tracked(), 0u);
}

TEST_F(OkxExecutionTrackerTest, OkxsPositionSeedsOursAndChecksIt) {
    const auto snapshot = tracker.on_position(parse(OkxPosition{.pos = "-3"}), NOW);
    ASSERT_TRUE(snapshot);
    EXPECT_EQ(snapshot->instrument_id, SWAP);
    EXPECT_EQ(snapshot->side, PositionSide::Short);
    EXPECT_EQ(snapshot->quantity, btc(30)); // 3 contracts
    EXPECT_EQ(snapshot->entry_price, Price(650005, 1));
    EXPECT_EQ(snapshot->mark_price, Price(651000, 1));
    EXPECT_EQ(snapshot->unrealized_pnl, Money(3, 1));
    EXPECT_EQ(snapshot->ts_venue, 3000ms);
    const auto* position = tracker.position(SWAP);
    ASSERT_NE(position, nullptr);
    EXPECT_EQ(position->side(), PositionSide::Short);
    EXPECT_EQ(position->quantity(), btc(30));

    ASSERT_TRUE(tracker.on_position(parse(OkxPosition{.pos = "-3"}), NOW));
    EXPECT_EQ(tracker.stats().position_mismatches, 0u);
    ASSERT_TRUE(tracker.on_position(parse(OkxPosition{.pos = "-4"}), NOW));
    EXPECT_EQ(tracker.stats().position_mismatches, 1u);

    const auto flat = tracker.on_position(parse(OkxPosition{.pos = "0", .avg_price = ""}), NOW);
    ASSERT_TRUE(flat);
    EXPECT_EQ(flat->side, PositionSide::Flat);
    EXPECT_FALSE(tracker.on_position(parse(OkxPosition{.pos_side = "long"}), NOW)) << "long/short mode";
}

namespace {
    // A funding bill of the account, as GET /api/v5/account/bills gives it.
    api::Bill funding_bill(const std::string_view inst_id, const std::string_view inst_type, const std::string_view type = "8") {
        return {.bal_chg = *scoof::protocol::parse_decimal("-0.0325"), .bill_id = "b1", .ccy = "USDT", .inst_id = std::string(inst_id),
                .inst_type = std::string(inst_type), .px = std::nullopt, .sub_type = "173", .sz = std::nullopt, .ts = 8h, .type = std::string(type)};
    }
}

TEST_F(OkxExecutionTrackerTest, FundingBillsArePaymentsOfASwapsPosition) {
    EXPECT_FALSE(tracker.on_funding(funding_bill("BTC-USDT-SWAP", "SWAP"), NOW)); // no position yet
    ASSERT_TRUE(tracker.on_position(parse(OkxPosition{.pos = "-3"}), NOW));

    const auto payment = tracker.on_funding(funding_bill("BTC-USDT-SWAP", "SWAP"), NOW);
    ASSERT_TRUE(payment);
    EXPECT_EQ(payment->instrument_id, SWAP);
    EXPECT_EQ(payment->currency.symbol(), "USDT");
    EXPECT_EQ(payment->amount, scoof::Money(-325, 4));
    EXPECT_FALSE(payment->rate); // OKX's bills give none
    EXPECT_FALSE(payment->mark_price);
    EXPECT_EQ(payment->ts_venue, 8h);
    EXPECT_EQ(tracker.position(SWAP)->funding(), scoof::Money(-325, 4));

    // Another type of bill, and a spot instrument's, are no funding.
    EXPECT_FALSE(tracker.on_funding(funding_bill("BTC-USDT-SWAP", "SWAP", "2"), NOW));
    EXPECT_FALSE(tracker.on_funding(funding_bill("BTC-USDT", "SPOT"), NOW));
    EXPECT_EQ(tracker.stats().funding_payments, 1u);
}
