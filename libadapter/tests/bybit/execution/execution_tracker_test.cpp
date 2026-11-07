#include <gtest/gtest.h>

#include <chrono>
#include <format>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <variant>
#include <vector>

#include "adapter/bybit/execution/ExecutionTracker.h"
#include "model/domain/Currencies.h"
#include "model/instrument/CryptoPerpetual.h"
#include "model/instrument/CurrencyPair.h"
#include "protocol/bybit/parser/WSParser.h"

namespace {
    namespace api = scoof::bybit;
    using scoof::ClientOrderId;
    using scoof::Money;
    using scoof::OrderEvent;
    using scoof::OrderSide;
    using scoof::OrderStatus;
    using scoof::OrderType;
    using scoof::PositionSide;
    using scoof::Price;
    using scoof::Quantity;
    using scoof::adapter::bybit::ExecutionTracker;
    using namespace std::chrono_literals;

    constexpr auto NOW = 99ms; // when everything is received
    constexpr auto LINEAR = *scoof::InstrumentId::from("BTCUSDT-LINEAR.BYBIT");
    constexpr auto SPOT = *scoof::InstrumentId::from("BTCUSDT-SPOT.BYBIT");
    const auto BTC = *scoof::Currency::from(8, "BTC");
    const auto USDT = *scoof::Currency::from(8, "USDT");

    // Linear prices at 0.10 (precision 2), sizes at 0.001; spot prices at 0.01, sizes at 0.000001.
    constexpr Price<> px(const std::int64_t raw) {
        return Price<>(raw, 2);
    }

    constexpr Quantity<> qty(const std::uint64_t raw) {
        return Quantity<>(raw, 3);
    }

    // The fields of a push of topic "order" the tests vary; the rest as Bybit sends them.
    struct BybitOrder final {
        std::string category = "linear";
        std::string order_id = "venue-1";
        std::string link_id = "my-1";
        std::string side = "Buy";
        std::string type = "Limit";
        std::string tif = "GTC";
        std::string status = "New";
        std::string price = "65000.00";
        std::string qty = "0.010";
        std::string cum_exec = "0";
        std::string trigger = "";
        std::string reject = "EC_NoError";
        long long updated = 1000;
    };

    struct BybitExecution final {
        std::string category = "linear";
        std::string exec_id = "trade-1";
        std::string order_id = "venue-1";
        std::string link_id = "my-1";
        std::string side = "Buy";
        std::string price = "65000.00";
        std::string qty = "0.004";
        std::string fee = "0.143";
        std::string fee_rate = "";
        std::string type = "Trade";
        bool maker = true;
        long long time = 2000;
    };

    struct BybitPosition final {
        std::string side = "Buy";
        std::string size = "0.010";
        std::string entry = "65000.50";
        int idx = 0;
        std::string updated = "3000";
    };

    api::Order parse(const BybitOrder& o) {
        const auto json = std::format(
            R"({{"id":"1","topic":"order","creationTime":1,"data":[{{"symbol":"BTCUSDT","orderId":"{}","side":"{}","orderType":"{}",
            "cancelType":"UNKNOWN","price":"{}","qty":"{}","orderIv":"","timeInForce":"{}","orderStatus":"{}","orderLinkId":"{}",
            "lastPriceOnCreated":"","reduceOnly":false,"leavesQty":"","leavesValue":"","cumExecQty":"{}","cumExecValue":"","avgPrice":"",
            "blockTradeId":"","positionIdx":0,"cumExecFee":"","closedPnl":"0","createdTime":"500","updatedTime":"{}","rejectReason":"{}",
            "stopOrderType":"","tpslMode":"","triggerPrice":"{}","takeProfit":"","stopLoss":"","category":"{}","placeType":"","smpType":"None"}}]}})",
            o.order_id, o.side, o.type, o.price, o.qty, o.tif, o.status, o.link_id, o.cum_exec, o.updated, o.reject, o.trigger, o.category);
        api::WSParser parser;
        const auto message = parser.parse(json);
        EXPECT_TRUE(message) << json;
        return std::get<api::OrderUpdate>(*message).data.at(0);
    }

    api::Execution parse(const BybitExecution& e) {
        const std::string fee = e.fee.empty() ? "" : std::format(R"("execFee":"{}",)", e.fee);
        const std::string type = e.type.empty() ? "" : std::format(R"("execType":"{}",)", e.type);
        const std::string fee_rate = e.fee_rate.empty() ? "" : std::format(R"("feeRate":"{}",)", e.fee_rate);
        const auto json = std::format(
            R"({{"topic":"execution","creationTime":1,"data":[{{"category":"{}","symbol":"BTCUSDT",{}"execId":"{}","execPrice":"{}","execQty":"{}",{}{}
            "isMaker":{},"orderId":"{}","orderLinkId":"{}","side":"{}","execTime":"{}","seq":1}}]}})",
            e.category, fee, e.exec_id, e.price, e.qty, type, fee_rate, e.maker, e.order_id, e.link_id, e.side, e.time);
        api::WSParser parser;
        const auto message = parser.parse(json);
        EXPECT_TRUE(message) << json;
        return std::get<api::ExecutionUpdate>(*message).data.at(0);
    }

    api::Position parse(const BybitPosition& p) {
        const auto json = std::format(
            R"({{"id":"1","topic":"position","creationTime":1,"data":[{{"positionIdx":{},"tradeMode":0,"riskId":1,"riskLimitValue":"2000000",
            "symbol":"BTCUSDT","side":"{}","size":"{}","entryPrice":"{}","leverage":"10","positionValue":"0","positionBalance":"0",
            "markPrice":"65100.00","positionIM":"0","positionMM":"0","takeProfit":"0","stopLoss":"0","trailingStop":"0","unrealisedPnl":"0.995",
            "cumRealisedPnl":"-1.5","curRealisedPnl":"0","createdTime":"1","updatedTime":"{}","tpslMode":"Full","liqPrice":"","bustPrice":"",
            "category":"linear","positionStatus":"Normal","adlRankIndicator":0,"autoAddMargin":0,"leverageSysUpdatedTime":"",
            "mmrSysUpdatedTime":"","seq":1,"isReduceOnly":false}}]}})",
            p.idx, p.side, p.size, p.entry, p.updated);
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
                    else if constexpr (std::is_same_v<E, scoof::OrderRejected>) return "rejected";
                    else if constexpr (std::is_same_v<E, scoof::OrderTriggered>) return "triggered";
                    else if constexpr (std::is_same_v<E, scoof::OrderUpdated>) return "updated";
                    else if constexpr (std::is_same_v<E, scoof::OrderCanceled>) return "canceled";
                    else if constexpr (std::is_same_v<E, scoof::OrderExpired>) return "expired";
                    else return "filled";
                },
                event));
        }
        return out;
    }

    using Kinds = std::vector<std::string>;

    class ExecutionTrackerTest: public testing::Test {
    protected:
        ExecutionTrackerTest() {
            const auto linear = *scoof::InstrumentSpec::from(LINEAR, Price<>(10, 2), qty(1), qty(1));
            instruments.add(*scoof::CryptoPerpetual::from(linear, BTC, USDT, USDT));
            const auto spot = *scoof::InstrumentSpec::from(SPOT, Price<>(1, 2), Quantity<>(1, 6), Quantity<>(1, 6));
            instruments.add(*scoof::CurrencyPair::from(spot, BTC, USDT));
        }

        // Our buy limit order for 0.010 at 65000.00, tracked before it is sent.
        void track_mine() {
            const auto& spec = scoof::spec_of(*instruments.find(LINEAR));
            ASSERT_TRUE(tracker.track(*scoof::Order::from(
                spec, {.client_order_id = id("my-1"), .side = OrderSide::Buy, .type = OrderType::Limit, .quantity = qty(10), .price = px(6500000)}, 1ms)));
        }

        static ClientOrderId id(const std::string_view value) {
            return *ClientOrderId::from(value);
        }

        scoof::Instruments instruments;
        scoof::Currencies currencies = [] {
            scoof::Currencies out;
            out.add(BTC);
            out.add(USDT);
            return out;
        }();
        ExecutionTracker tracker{instruments, currencies};
    };
}

TEST_F(ExecutionTrackerTest, AWalletIsTheBalancesOfTheCoinsKnown) {
    const auto coin = [](const std::string_view name, const std::optional<scoof::protocol::Decimal> total, const std::optional<scoof::protocol::Decimal> locked = {}) {
        scoof::bybit::CoinBalance out;
        out.coin = name;
        out.wallet_balance = total;
        out.locked = locked;
        return out;
    };
    scoof::bybit::Wallet wallet;
    wallet.account_type = "UNIFIED";
    // 0.0245754 BTC, 0.01 of it in a spot sell; USDT finer than its precision, which is not rounded up.
    wallet.coins.push_back(coin("BTC", scoof::protocol::Decimal(245754, 7), scoof::protocol::Decimal(1, 2)));
    wallet.coins.push_back(coin("USDT", scoof::protocol::Decimal(1234567899, 9)));
    wallet.coins.push_back(coin("XYZ", scoof::protocol::Decimal(1, 0))); // no instrument has it
    wallet.coins.push_back(coin("BTC", std::nullopt));                 // no balance
    const auto balances = tracker.on_wallet(wallet);
    ASSERT_EQ(balances.size(), 2u);
    EXPECT_EQ(balances[0].currency(), BTC);
    EXPECT_EQ(balances[0].total(), Money<>(2457540, 8));
    EXPECT_EQ(balances[0].locked(), Money<>(1000000, 8));
    EXPECT_EQ(balances[1].currency(), USDT);
    EXPECT_EQ(balances[1].total(), Money<>(123456789, 8));
    EXPECT_EQ(balances[1].locked(), Money<>(0, 8));
}

TEST_F(ExecutionTrackerTest, OurOrderMovesThroughItsLife) {
    track_mine();
    EXPECT_EQ(kinds(tracker.on_order(parse(BybitOrder{}), NOW)), (Kinds{"submitted", "accepted"}));
    const auto* order = tracker.order(id("my-1"));
    ASSERT_NE(order, nullptr);
    EXPECT_EQ(order->status(), OrderStatus::Accepted);
    EXPECT_EQ(order->venue_order_id()->value(), "venue-1");
    EXPECT_EQ(order->ts_last_venue(), scoof::VenueTime(1000ms));

    const auto events = tracker.on_execution(parse(BybitExecution{}), NOW);
    ASSERT_EQ(kinds(events), (Kinds{"filled"}));
    const auto& fill = std::get<scoof::OrderFilled>(events[0]);
    EXPECT_EQ(fill.instrument_id, LINEAR);
    EXPECT_EQ(fill.trade_id.value(), "trade-1");
    EXPECT_EQ(fill.last_quantity, qty(4));
    EXPECT_EQ(fill.last_price, px(6500000));
    EXPECT_EQ(fill.liquidity_side, scoof::LiquiditySide::Maker);
    EXPECT_EQ(fill.commission, Money<>(143, 3));
    EXPECT_EQ(fill.commission_currency, USDT); // the settlement coin
    EXPECT_EQ(fill.ts_venue, 2000ms);
    EXPECT_EQ(fill.ts_local, NOW);
    EXPECT_EQ(order->status(), OrderStatus::PartiallyFilled);

    EXPECT_TRUE(tracker.on_order(parse(BybitOrder{.status = "PartiallyFilled", .cum_exec = "0.004"}), NOW).empty());
    EXPECT_EQ(kinds(tracker.on_execution(parse(BybitExecution{.exec_id = "trade-2", .qty = "0.006"}), NOW)), (Kinds{"filled"}));
    EXPECT_EQ(order->status(), OrderStatus::Filled);
    EXPECT_TRUE(tracker.on_order(parse(BybitOrder{.status = "Filled", .cum_exec = "0.010"}), NOW).empty());

    const auto* position = tracker.position(LINEAR);
    ASSERT_NE(position, nullptr);
    EXPECT_EQ(position->side(), PositionSide::Long);
    EXPECT_EQ(position->quantity(), qty(10));
    EXPECT_EQ(position->average_open_price(), px(6500000));

    EXPECT_EQ(tracker.forget_closed(), 1u);
    EXPECT_EQ(tracker.order(id("my-1")), nullptr);
    EXPECT_EQ(tracker.stats().refused, 0u);
}

TEST_F(ExecutionTrackerTest, AnOrderPlacedElsewhereIsTrackedFromItsFirstUpdate) {
    // No orderLinkId: it goes by Bybit's id. PostOnly is a limit order that only rests.
    EXPECT_EQ(kinds(tracker.on_order(parse(BybitOrder{.order_id = "venue-9", .link_id = "", .side = "Sell", .tif = "PostOnly"}), NOW)),
              (Kinds{"submitted", "accepted"}));
    const auto* order = tracker.order(id("venue-9"));
    ASSERT_NE(order, nullptr);
    EXPECT_EQ(order->side(), OrderSide::Sell);
    EXPECT_EQ(order->type(), OrderType::Limit);
    EXPECT_EQ(order->quantity(), qty(10));
    EXPECT_EQ(order->price(), px(6500000));
    EXPECT_TRUE(order->post_only());
    EXPECT_EQ(order->time_in_force(), scoof::TimeInForce::GoodTillCancel);
    EXPECT_EQ(order->ts_local(), 500ms); // made when Bybit says it was
}

TEST_F(ExecutionTrackerTest, AnAmendmentUpdatesTheOrder) {
    track_mine();
    static_cast<void>(tracker.on_order(parse(BybitOrder{}), NOW));
    const auto events = tracker.on_order(parse(BybitOrder{.price = "64990.00", .qty = "0.020", .updated = 1500}), NOW);
    ASSERT_EQ(kinds(events), (Kinds{"updated"}));
    const auto* order = tracker.order(id("my-1"));
    EXPECT_EQ(order->quantity(), qty(20));
    EXPECT_EQ(order->price(), px(6499000));
    // The same again changes nothing.
    EXPECT_TRUE(tracker.on_order(parse(BybitOrder{.price = "64990.00", .qty = "0.020"}), NOW).empty());
}

TEST_F(ExecutionTrackerTest, ACancelWaitsForTheFillsBeforeIt) {
    track_mine();
    static_cast<void>(tracker.on_order(parse(BybitOrder{}), NOW));
    // The order stream says 0.004 filled and the rest canceled, before the execution stream says so.
    EXPECT_TRUE(tracker.on_order(parse(BybitOrder{.status = "PartiallyFilledCanceled", .cum_exec = "0.004"}), NOW).empty());
    EXPECT_TRUE(tracker.order(id("my-1"))->is_open());
    EXPECT_EQ(kinds(tracker.on_execution(parse(BybitExecution{}), NOW)), (Kinds{"filled", "canceled"}));
    const auto* order = tracker.order(id("my-1"));
    EXPECT_EQ(order->status(), OrderStatus::Canceled);
    EXPECT_EQ(order->filled_quantity(), qty(4));
    EXPECT_EQ(tracker.stats().refused, 0u);
}

TEST_F(ExecutionTrackerTest, FillsOfAnOrderNotSeenYetWaitForIt) {
    const auto first = tracker.on_execution(parse(BybitExecution{.order_id = "venue-9", .link_id = ""}), NOW);
    EXPECT_EQ(kinds(first), (Kinds{"filled"}));
    EXPECT_EQ(tracker.position(LINEAR)->quantity(), qty(4)); // the position moves at once
    EXPECT_EQ(kinds(tracker.on_order(parse(BybitOrder{.order_id = "venue-9", .link_id = "", .status = "PartiallyFilled", .cum_exec = "0.004"}), NOW)),
              (Kinds{"submitted", "accepted", "filled"}));
    EXPECT_EQ(tracker.order(id("venue-9"))->filled_quantity(), qty(4));
    EXPECT_EQ(tracker.position(LINEAR)->quantity(), qty(4)); // not twice
}

TEST_F(ExecutionTrackerTest, AStopOrderIsAcceptedThenTriggered) {
    const BybitOrder stop{.order_id = "venue-5", .link_id = "", .side = "Sell", .type = "Market", .status = "Untriggered", .price = "0", .trigger = "64000.00"};
    EXPECT_EQ(kinds(tracker.on_order(parse(stop), NOW)), (Kinds{"submitted", "accepted"}));
    const auto* order = tracker.order(id("venue-5"));
    ASSERT_NE(order, nullptr);
    EXPECT_EQ(order->type(), OrderType::StopMarket);
    EXPECT_EQ(order->trigger_price(), px(6400000));
    EXPECT_FALSE(order->price());

    auto triggered = stop;
    triggered.status = "Triggered";
    EXPECT_EQ(kinds(tracker.on_order(parse(triggered), NOW)), (Kinds{"triggered"}));
    EXPECT_EQ(order->status(), OrderStatus::Triggered);
}

TEST_F(ExecutionTrackerTest, ARejectionSaysWhy) {
    track_mine();
    EXPECT_EQ(kinds(tracker.on_order(parse(BybitOrder{.status = "Rejected", .reject = "EC_PostOnlyWillTakeLiquidity"}), NOW)), (Kinds{"submitted", "rejected"}));
    EXPECT_EQ(tracker.order(id("my-1"))->reject_reason(), "EC_PostOnlyWillTakeLiquidity");
}

TEST_F(ExecutionTrackerTest, OnlyTradesAreFills) {
    EXPECT_TRUE(tracker.on_execution(parse(BybitExecution{.type = "Funding"}), NOW).empty());
    EXPECT_EQ(tracker.stats().not_trades, 1u);
    EXPECT_EQ(tracker.position(LINEAR), nullptr);
    // "execution.fast" sends neither the type nor the fee: a trade, charged nothing that we know of.
    const auto events = tracker.on_execution(parse(BybitExecution{.fee = "", .type = ""}), NOW);
    ASSERT_EQ(events.size(), 1u);
    EXPECT_EQ(std::get<scoof::OrderFilled>(events[0]).commission, Money<>(0, 8));
}

TEST_F(ExecutionTrackerTest, ATradeSentTwiceCountsOnce) {
    // As when both "execution" and "execution.fast" are subscribed to.
    track_mine();
    static_cast<void>(tracker.on_order(parse(BybitOrder{}), NOW));
    ASSERT_EQ(tracker.on_execution(parse(BybitExecution{}), NOW).size(), 1u);
    EXPECT_TRUE(tracker.on_execution(parse(BybitExecution{.fee = "", .type = ""}), NOW).empty());
    EXPECT_EQ(tracker.position(LINEAR)->quantity(), qty(4));
}

TEST_F(ExecutionTrackerTest, ATradeSentAgainAfterItsOrderClosedCountsOnce) {
    // As a sync after a reconnect may send the fills of an order that closed in the meantime.
    track_mine();
    static_cast<void>(tracker.on_order(parse(BybitOrder{}), NOW));
    ASSERT_EQ(tracker.on_execution(parse(BybitExecution{.qty = "0.010"}), NOW).size(), 1u);
    static_cast<void>(tracker.on_order(parse(BybitOrder{.status = "Filled", .cum_exec = "0.010"}), NOW));
    ASSERT_EQ(tracker.order(id("my-1"))->status(), OrderStatus::Filled);

    EXPECT_TRUE(tracker.on_execution(parse(BybitExecution{.qty = "0.010"}), NOW).empty());
    EXPECT_EQ(tracker.position(LINEAR)->quantity(), qty(10)); // not twice
}

TEST_F(ExecutionTrackerTest, SpotFeesAreInTheCoinReceived) {
    const auto bought = tracker.on_execution(parse(BybitExecution{.category = "spot", .qty = "0.000100", .fee = "0.0000001"}), NOW);
    ASSERT_EQ(bought.size(), 1u);
    EXPECT_EQ(std::get<scoof::OrderFilled>(bought[0]).commission_currency, BTC);
    EXPECT_EQ(std::get<scoof::OrderFilled>(bought[0]).instrument_id, SPOT);
    const auto sold = tracker.on_execution(parse(BybitExecution{.category = "spot", .exec_id = "trade-2", .side = "Sell", .qty = "0.000100", .fee = "0.0065"}), NOW);
    ASSERT_EQ(sold.size(), 1u);
    EXPECT_EQ(std::get<scoof::OrderFilled>(sold[0]).commission_currency, USDT);
}

TEST_F(ExecutionTrackerTest, WhatTheModelCannotHoldIsSkipped) {
    // A spot market buy, which Bybit sizes in USDT.
    EXPECT_TRUE(tracker.on_order(parse(BybitOrder{.category = "spot", .link_id = "", .type = "Market", .tif = "IOC", .price = "0", .qty = "100"}), NOW).empty());
    // A price finer than the tick.
    EXPECT_TRUE(tracker.on_execution(parse(BybitExecution{.price = "65000.001"}), NOW).empty());
    // An instrument not loaded.
    EXPECT_TRUE(tracker.on_execution(parse(BybitExecution{.category = "inverse"}), NOW).empty());
    EXPECT_EQ(tracker.stats().skipped, 3u);
    EXPECT_EQ(tracker.tracked(), 0u);
}

TEST_F(ExecutionTrackerTest, APositionBybitGivesNoTimeForHasNoVenueTime) {
    const auto snapshot = tracker.on_position(parse(BybitPosition{.updated = ""}), NOW);
    ASSERT_TRUE(snapshot);
    EXPECT_FALSE(snapshot->ts_venue);
    EXPECT_EQ(snapshot->ts_local, NOW);
}

TEST_F(ExecutionTrackerTest, BybitsPositionSeedsOursAndChecksIt) {
    const auto snapshot = tracker.on_position(parse(BybitPosition{}), NOW);
    ASSERT_TRUE(snapshot);
    EXPECT_EQ(snapshot->instrument_id, LINEAR);
    EXPECT_EQ(snapshot->side, PositionSide::Long);
    EXPECT_EQ(snapshot->quantity, qty(10));
    EXPECT_EQ(snapshot->entry_price, Price<>(6500050, 2));
    EXPECT_EQ(snapshot->mark_price, Price<>(6510000, 2));
    EXPECT_FALSE(snapshot->liquidation_price); // ""
    EXPECT_EQ(snapshot->realized_pnl, Money<>(-15, 1));
    EXPECT_EQ(snapshot->ts_venue, 3000ms);

    const auto* position = tracker.position(LINEAR);
    ASSERT_NE(position, nullptr);
    EXPECT_EQ(position->quantity(), qty(10));
    EXPECT_EQ(position->cost_basis(), Money<>(65000500, 5)); // 65000.50 * 0.010

    static_cast<void>(tracker.on_position(parse(BybitPosition{}), NOW));
    EXPECT_EQ(tracker.stats().position_mismatches, 0u);
    static_cast<void>(tracker.on_position(parse(BybitPosition{.size = "0.020"}), NOW)); // fills we did not see
    EXPECT_EQ(tracker.stats().position_mismatches, 1u);
    EXPECT_EQ(tracker.position(LINEAR)->quantity(), qty(10)); // ours stays, until reset
    ASSERT_TRUE(tracker.reset_position(*tracker.on_position(parse(BybitPosition{.size = "0.020"}), NOW)));
    EXPECT_EQ(tracker.position(LINEAR)->quantity(), qty(20));

    const auto flat = tracker.on_position(parse(BybitPosition{.side = "", .size = "0", .entry = "0"}), NOW);
    ASSERT_TRUE(flat);
    EXPECT_EQ(flat->side, PositionSide::Flat);
    EXPECT_FALSE(flat->entry_price);
    EXPECT_FALSE(tracker.on_position(parse(BybitPosition{.idx = 1}), NOW)) << "hedge mode";
}

TEST_F(ExecutionTrackerTest, OurOrderFilledBeforeItsFirstUpdate) {
    // The execution stream is ahead of the order stream.
    track_mine();
    EXPECT_EQ(kinds(tracker.on_execution(parse(BybitExecution{}), NOW)), (Kinds{"submitted", "filled"}));
    const auto* order = tracker.order(id("my-1"));
    EXPECT_EQ(order->status(), OrderStatus::PartiallyFilled);
    EXPECT_EQ(order->filled_quantity(), qty(4));
    EXPECT_EQ(order->venue_order_id()->value(), "venue-1"); // from the fill
    EXPECT_TRUE(tracker.on_order(parse(BybitOrder{.status = "PartiallyFilled", .cum_exec = "0.004"}), NOW).empty());
    EXPECT_EQ(tracker.stats().refused, 0u);
}

namespace {
    // Funding of the position of 0.010 BTCUSDT at its funding time, eight hours in, at a mark
    // of 65100.00: Bybit's fee is what the position paid.
    BybitExecution funding(const std::string_view fee, const std::string_view rate, const std::string_view category = "linear") {
        return {.category = std::string(category), .exec_id = "funding-1", .order_id = "", .link_id = "", .price = "65100.00", .qty = "0.010",
                .fee = std::string(fee), .fee_rate = std::string(rate), .type = "Funding", .maker = false, .time = 28'800'000};
    }
}

TEST_F(ExecutionTrackerTest, FundingIsAPaymentAppliedToItsPosition) {
    static_cast<void>(tracker.on_position(parse(BybitPosition{}), NOW)); // long 0.010
    const auto paid = parse(funding("0.3255", "0.0005"));
    ASSERT_TRUE(ExecutionTracker::is_funding(paid));

    const auto payment = tracker.on_funding(paid, NOW);
    ASSERT_TRUE(payment);
    EXPECT_EQ(payment->instrument_id, LINEAR);
    EXPECT_EQ(payment->currency, USDT);
    EXPECT_EQ(payment->amount, Money<>(-3255, 4)); // paid
    EXPECT_EQ(payment->rate, scoof::Rate<>(5, 4));
    EXPECT_EQ(payment->mark_price, px(6510000));
    EXPECT_EQ(payment->ts_venue, 28'800'000ms);
    EXPECT_EQ(payment->ts_local, NOW);

    // Paid back the next time, at a rate below zero.
    ASSERT_TRUE(tracker.on_funding(parse(funding("-0.1", "-0.0002")), NOW));
    EXPECT_EQ(tracker.position(LINEAR)->funding(), Money<>(-2255, 4));
    EXPECT_EQ(tracker.position(LINEAR)->realized_pnl().raw(), 0); // funding is no profit of the trades
    EXPECT_EQ(tracker.stats().funding_payments, 2u);
}

TEST_F(ExecutionTrackerTest, FundingOfNoPositionKeptHereIsSkipped) {
    EXPECT_FALSE(tracker.on_funding(parse(funding("0.3255", "0.0005")), NOW)); // not seeded
    EXPECT_FALSE(tracker.on_funding(parse(funding("0.3255", "")), NOW));       // no rate
    EXPECT_FALSE(tracker.on_funding(parse(funding("0.3255", "0.0005", "spot")), NOW));
    EXPECT_EQ(tracker.stats().skipped, 3u);
    EXPECT_EQ(tracker.stats().funding_payments, 0u);
    EXPECT_FALSE(ExecutionTracker::is_funding(parse(BybitExecution{})));
}
