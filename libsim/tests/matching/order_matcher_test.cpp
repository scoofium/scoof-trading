#include <gtest/gtest.h>

#include <chrono>
#include <cstdint>
#include <format>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "sim/matching/OrderMatcher.h"
#include "sim/matching/TouchFill.h"
#include "support/sim_test_support.h"

namespace {
    using scoof::ClientOrderId;
    using scoof::OrderSide;
    using scoof::OrderType;
    using scoof::Price;
    using scoof::Quantity;
    using scoof::TimeInForce;
    using scoof::sim::MatchCancel;
    using scoof::sim::MatchEvent;
    using scoof::sim::MatchFill;
    using scoof::sim::MatchingOptions;
    using scoof::sim::MatchTrigger;
    using scoof::sim::OrderMatcher;
    using scoof::sim::WorkingOrder;
    using scoof::sim::test::quote;
    using scoof::sim::test::trade;

    using Events = std::vector<std::string>;

    // As "fill <id> <quantity>@<price> maker|taker", "trigger <id>", "cancel <id>", in raw units.
    std::string describe(const MatchEvent& event) {
        if (const auto* fill = std::get_if<MatchFill>(&event)) {
            return std::format("fill {} {}@{} {}", fill->id.value(), fill->quantity.raw(), fill->price.raw(), to_string(fill->liquidity));
        }
        if (const auto* trigger = std::get_if<MatchTrigger>(&event)) {
            return std::format("trigger {}", trigger->id.value());
        }
        return std::format("cancel {}", std::get<MatchCancel>(event).id.value());
    }

    // An order of `quantity` thousandths; at `price` tenths for a limit, `trigger` tenths for a stop.
    WorkingOrder make(const std::string_view id, const OrderSide side, const OrderType type, const std::uint64_t quantity,
                      const std::optional<std::int64_t> price = std::nullopt, const std::optional<std::int64_t> trigger = std::nullopt,
                      const TimeInForce time_in_force = TimeInForce::GoodTillCancel, const bool post_only = false) {
        // value() throws, failing the test, for prices that do not fit the type.
        return WorkingOrder::from(*ClientOrderId::from(id), side, type, Quantity(quantity, 3), price ? std::optional(Price(*price, 1)) : std::nullopt,
                                  trigger ? std::optional(Price(*trigger, 1)) : std::nullopt, time_in_force, post_only)
            .value();
    }

    WorkingOrder limit(const std::string_view id, const OrderSide side, const std::uint64_t quantity, const std::int64_t price,
                       const TimeInForce time_in_force = TimeInForce::GoodTillCancel, const bool post_only = false) {
        return make(id, side, OrderType::Limit, quantity, price, std::nullopt, time_in_force, post_only);
    }

    class OrderMatcherTest: public testing::Test {
    protected:
        // What adding `order` did; "refused: <reason>" if refused.
        Events add(WorkingOrder order) {
            std::vector<MatchEvent> out;
            const auto added = matcher.add(std::move(order), out);
            return added ? described(out) : Events{std::format("refused: {}", to_string(added.error()))};
        }

        Events on_quote(const std::int64_t bid, const std::int64_t ask) {
            std::vector<MatchEvent> out;
            matcher.on_quote(quote(bid, ask), out);
            return described(out);
        }

        Events on_trade(const std::int64_t price, const std::uint64_t size = 1000) {
            std::vector<MatchEvent> out;
            matcher.on_trade(trade(price, size), out);
            return described(out);
        }

        // A trade by a seller, which takes from the bids; on_trade()'s are a buyer's.
        Events on_sale(const std::int64_t price, const std::uint64_t size) {
            static std::uint64_t next = 0;
            std::vector<MatchEvent> out;
            matcher.on_trade(*scoof::TradeTick::from(scoof::sim::test::btc(), Price(price, 1), Quantity(size, 3), scoof::AggressorSide::Seller, std::format("s{}", ++next),
                                                     std::chrono::milliseconds(0), std::chrono::milliseconds(0)), out);
            return described(out);
        }

        static Events described(const std::vector<MatchEvent>& events) {
            Events out;
            for (const auto& event: events) {
                out.push_back(describe(event));
            }
            return out;
        }

        OrderMatcher matcher{scoof::sim::test::btc_spec()};
    };
}

TEST_F(OrderMatcherTest, AMarketOrderTakesTheOtherSideAllAtOnce) {
    EXPECT_EQ(add(make("m0", OrderSide::Buy, OrderType::Market, 1000)), Events{"refused: no market to trade against"});
    on_quote(1000, 1005); // 100.0 / 100.5
    EXPECT_EQ(add(make("m1", OrderSide::Buy, OrderType::Market, 1000)), Events{"fill m1 1000@1005 taker"});
    EXPECT_EQ(add(make("m2", OrderSide::Sell, OrderType::Market, 2500)), Events{"fill m2 2500@1000 taker"});
    EXPECT_EQ(matcher.size(), 0u);
}

TEST_F(OrderMatcherTest, WithoutQuotesTheLastTradeStandsInForTheBook) {
    on_trade(1010);
    EXPECT_EQ(add(make("m1", OrderSide::Buy, OrderType::Market, 1000)), Events{"fill m1 1000@1010 taker"});
    EXPECT_EQ(add(limit("l1", OrderSide::Sell, 1000, 1005)), Events{"fill l1 1000@1010 taker"});
}

TEST_F(OrderMatcherTest, SlippageWorsensWhatATakerPaysButNeverPastItsLimit) {
    matcher = OrderMatcher(scoof::sim::test::btc_spec(), MatchingOptions{.slippage_ticks = 2});
    on_quote(1000, 1005);
    EXPECT_EQ(add(make("m1", OrderSide::Buy, OrderType::Market, 1000)), Events{"fill m1 1000@1007 taker"});
    EXPECT_EQ(add(make("m2", OrderSide::Sell, OrderType::Market, 1000)), Events{"fill m2 1000@998 taker"});
    EXPECT_EQ(add(limit("l1", OrderSide::Buy, 1000, 1006)), Events{"fill l1 1000@1006 taker"});
}

TEST_F(OrderMatcherTest, AMarketableLimitTakesAtTheBookNotAtItsPrice) {
    on_quote(1000, 1005);
    EXPECT_EQ(add(limit("l1", OrderSide::Buy, 1000, 1010)), Events{"fill l1 1000@1005 taker"});
    EXPECT_EQ(add(limit("l2", OrderSide::Sell, 1000, 990)), Events{"fill l2 1000@1000 taker"});
}

TEST_F(OrderMatcherTest, APostOnlyOrderThatWouldTakeIsRefused) {
    on_quote(1000, 1005);
    EXPECT_EQ(add(limit("p1", OrderSide::Buy, 1000, 1005, TimeInForce::GoodTillCancel, true)), Events{"refused: a post-only order would take liquidity"});
    EXPECT_EQ(add(limit("p2", OrderSide::Buy, 1000, 1004, TimeInForce::GoodTillCancel, true)), Events{});
    EXPECT_NE(matcher.find(*ClientOrderId::from("p2")), nullptr);
}

TEST_F(OrderMatcherTest, ARestingLimitFillsWholeAtItsPriceOnceTheBookReachesIt) {
    on_quote(1000, 1005);
    EXPECT_EQ(add(limit("b1", OrderSide::Buy, 1000, 995)), Events{});
    EXPECT_EQ(add(limit("s1", OrderSide::Sell, 1000, 1010)), Events{});
    EXPECT_EQ(on_quote(990, 996), Events{});
    EXPECT_EQ(on_quote(988, 995), Events{"fill b1 1000@995 maker"});
    EXPECT_EQ(on_quote(1012, 1015), Events{"fill s1 1000@1010 maker"});
    EXPECT_EQ(matcher.size(), 0u);
}

TEST_F(OrderMatcherTest, ARestingLimitFillsOnATradeThroughItNotAtIt) {
    on_quote(1000, 1005);
    add(limit("b1", OrderSide::Buy, 1000, 995));
    EXPECT_EQ(on_trade(995), Events{});
    EXPECT_EQ(on_trade(994), Events{"fill b1 1000@995 maker"});
}

TEST_F(OrderMatcherTest, FillingOnTouchTakesNoMoreThanTheTrade) {
    matcher = OrderMatcher(scoof::sim::test::btc_spec(), MatchingOptions{.touch = scoof::sim::TouchFill::Always});
    on_quote(1000, 1005);
    add(limit("b1", OrderSide::Buy, 1000, 995));
    EXPECT_EQ(on_sale(995, 400), Events{"fill b1 400@995 maker"});
    EXPECT_EQ(matcher.find(*ClientOrderId::from("b1"))->leaves, Quantity(600, 3));
    EXPECT_EQ(on_sale(995, 5000), Events{"fill b1 600@995 maker"});
    EXPECT_EQ(matcher.size(), 0u);
}

TEST_F(OrderMatcherTest, OrdersOfOnePriceShareATradeThatTouchesThem) {
    matcher = OrderMatcher(scoof::sim::test::btc_spec(), MatchingOptions{.touch = scoof::sim::TouchFill::Always});
    on_quote(1000, 1005);
    add(limit("b1", OrderSide::Buy, 300, 995));
    add(limit("b2", OrderSide::Buy, 300, 995));
    add(limit("b3", OrderSide::Buy, 300, 995));
    // 500 traded, not 500 for each: the first whole, the second what is left, the third nothing.
    EXPECT_EQ(on_sale(995, 500), (Events{"fill b1 300@995 maker", "fill b2 200@995 maker"}));
    EXPECT_EQ(matcher.find(*ClientOrderId::from("b2"))->leaves, Quantity(100, 3));
    EXPECT_EQ(matcher.find(*ClientOrderId::from("b3"))->leaves, Quantity(300, 3));
}

TEST_F(OrderMatcherTest, ATouchFillsOnlyTheSideTheTradeTookFrom) {
    matcher = OrderMatcher(scoof::sim::test::btc_spec(), MatchingOptions{.touch = scoof::sim::TouchFill::Always});
    on_quote(1000, 1005);
    add(limit("b1", OrderSide::Buy, 1000, 995));
    EXPECT_EQ(on_trade(995, 400), Events{}); // a buyer's, which took an offer there, not this bid
    EXPECT_EQ(on_sale(995, 400), Events{"fill b1 400@995 maker"});
}

TEST_F(OrderMatcherTest, ATradeOfNoPriceOrNoSizeIsNoneAtAll) {
    on_quote(1000, 1005);
    add(limit("b1", OrderSide::Buy, 1000, 995));
    EXPECT_EQ(add(make("down", OrderSide::Sell, OrderType::StopMarket, 1000, std::nullopt, 990)), Events{});
    // Below every bid and every stop, were it a price: what a gap in the data looks like.
    EXPECT_EQ(on_trade(0), Events{});
    EXPECT_EQ(on_trade(0, 0), Events{});
    EXPECT_EQ(on_trade(994, 0), Events{});
    EXPECT_EQ(matcher.size(), 2u);
    EXPECT_EQ(matcher.last(), std::nullopt);
}

TEST_F(OrderMatcherTest, ImmediateOrCancelAndFillOrKillCancelWhatCannotFillAtOnce) {
    on_quote(1000, 1005);
    EXPECT_EQ(add(limit("i1", OrderSide::Buy, 1000, 990, TimeInForce::ImmediateOrCancel)), Events{"cancel i1"});
    EXPECT_EQ(add(limit("f1", OrderSide::Buy, 1000, 990, TimeInForce::FillOrKill)), Events{"cancel f1"});
    EXPECT_EQ(add(limit("i2", OrderSide::Buy, 1000, 1005, TimeInForce::ImmediateOrCancel)), Events{"fill i2 1000@1005 taker"});
    EXPECT_EQ(matcher.size(), 0u);
}

TEST_F(OrderMatcherTest, AStopTriggersAtItsPriceAndTakesNoBetterThanTheTradeThatReachedIt) {
    on_quote(1000, 1005);
    EXPECT_EQ(add(make("up", OrderSide::Buy, OrderType::StopMarket, 1000, std::nullopt, 1010)), Events{});
    EXPECT_EQ(add(make("down", OrderSide::Sell, OrderType::StopMarket, 1000, std::nullopt, 990)), Events{});
    EXPECT_EQ(on_quote(1004, 1009), Events{});
    // The quote's ask is stale against the trade: the fill is at the trade's price.
    EXPECT_EQ(on_trade(1010), (Events{"trigger up", "fill up 1000@1010 taker"}));
    EXPECT_EQ(on_quote(988, 989), (Events{"trigger down", "fill down 1000@988 taker"}));
}

TEST_F(OrderMatcherTest, AStopWhoseTriggerIsReachedAlreadyIsRefused) {
    on_quote(1000, 1005);
    EXPECT_EQ(add(make("s1", OrderSide::Buy, OrderType::StopMarket, 1000, std::nullopt, 1005)), Events{"refused: the trigger price is reached already"});
    EXPECT_EQ(add(make("s2", OrderSide::Sell, OrderType::StopMarket, 1000, std::nullopt, 1000)), Events{"refused: the trigger price is reached already"});
}

TEST_F(OrderMatcherTest, AStopLimitTriggersIntoALimitThatMayRest) {
    on_quote(1000, 1005);
    EXPECT_EQ(add(make("s1", OrderSide::Sell, OrderType::StopLimit, 1000, 995, 990)), Events{});
    EXPECT_EQ(on_trade(989), Events{"trigger s1"}); // sells no lower than 99.5: rests there
    EXPECT_EQ(on_quote(996, 999), Events{"fill s1 1000@995 maker"});
}

TEST_F(OrderMatcherTest, AStopWaitsThenRestsAtItsLimitWithNoTriggerLeft) {
    on_quote(1000, 1005);
    add(make("s1", OrderSide::Sell, OrderType::StopLimit, 1000, 995, 990, TimeInForce::GoodTillCancel, true));
    const auto state = [&] { return matcher.find(*ClientOrderId::from("s1"))->state; };
    EXPECT_EQ(state(), WorkingOrder::State(WorkingOrder::Waiting{.trigger = Price(990, 1), .limit = Price(995, 1), .post_only = true}));

    // While it waits, both its prices may move; its limit is what it rests at once triggered.
    std::vector<MatchEvent> out;
    ASSERT_TRUE(matcher.modify(*ClientOrderId::from("s1"), std::nullopt, Price(994, 1), Price(989, 1), out));
    EXPECT_EQ(on_trade(989), Events{"trigger s1"});
    const auto* resting = std::get_if<WorkingOrder::Resting>(&matcher.find(*ClientOrderId::from("s1"))->state);
    ASSERT_NE(resting, nullptr);
    EXPECT_EQ(resting->price, Price(994, 1));
    EXPECT_TRUE(resting->post_only);

    // Triggered, it has no trigger price to move, and keeps its terms.
    EXPECT_EQ(matcher.modify(*ClientOrderId::from("s1"), std::nullopt, std::nullopt, Price(980, 1), out).error(), scoof::sim::MatchRefusal::prices_unfit);
    EXPECT_EQ(matcher.find(*ClientOrderId::from("s1"))->trigger_price(), std::nullopt);
    EXPECT_TRUE(out.empty());
}

TEST_F(OrderMatcherTest, APriceOnlyForAnOrderThatHasOne) {
    on_quote(1000, 1005);
    add(make("up", OrderSide::Buy, OrderType::StopMarket, 1000, std::nullopt, 1010));
    std::vector<MatchEvent> out;
    // A stop market order takes the market's price once triggered: it has no limit to move.
    EXPECT_EQ(matcher.modify(*ClientOrderId::from("up"), std::nullopt, Price(1020, 1), std::nullopt, out).error(), scoof::sim::MatchRefusal::prices_unfit);
    EXPECT_EQ(matcher.find(*ClientOrderId::from("up"))->price(), std::nullopt);
    EXPECT_TRUE(out.empty());
}

TEST_F(OrderMatcherTest, AModifyMayMoveAnOrderIntoTheMarket) {
    on_quote(1000, 1005);
    add(limit("b1", OrderSide::Buy, 1000, 990));
    add(limit("p1", OrderSide::Buy, 1000, 990, TimeInForce::GoodTillCancel, true));
    std::vector<MatchEvent> out;

    EXPECT_FALSE(matcher.modify(*ClientOrderId::from("nope"), std::nullopt, Price(1000, 1), std::nullopt, out));
    EXPECT_EQ(matcher.modify(*ClientOrderId::from("p1"), std::nullopt, Price(1005, 1), std::nullopt, out).error(), scoof::sim::MatchRefusal::would_take_liquidity);
    EXPECT_EQ(matcher.find(*ClientOrderId::from("p1"))->price(), Price(990, 1)); // kept

    ASSERT_TRUE(matcher.modify(*ClientOrderId::from("b1"), Quantity(500, 3), std::nullopt, std::nullopt, out));
    EXPECT_TRUE(out.empty());
    ASSERT_TRUE(matcher.modify(*ClientOrderId::from("b1"), std::nullopt, Price(1010, 1), std::nullopt, out));
    EXPECT_EQ(described(out), Events{"fill b1 500@1005 taker"});
    EXPECT_EQ(matcher.find(*ClientOrderId::from("b1")), nullptr);
}

TEST_F(OrderMatcherTest, ACanceledOrderIsGone) {
    on_quote(1000, 1005);
    add(limit("b1", OrderSide::Buy, 1000, 990));
    EXPECT_TRUE(matcher.cancel(*ClientOrderId::from("b1")));
    EXPECT_FALSE(matcher.cancel(*ClientOrderId::from("b1")));
    EXPECT_EQ(on_quote(980, 985), Events{});
}

TEST_F(OrderMatcherTest, WhatCannotBeWorkedIsRefused) {
    EXPECT_EQ(add(make("m1", OrderSide::Buy, OrderType::Market, 1000)), Events{"refused: no market to trade against"});
    on_quote(1000, 1005);
    EXPECT_EQ(add(limit("z1", OrderSide::Buy, 0, 990)), Events{"refused: nothing to fill"});
    EXPECT_EQ(add(limit("b1", OrderSide::Buy, 1000, 990)), Events{});
    EXPECT_EQ(add(limit("b1", OrderSide::Sell, 1000, 1010)), Events{"refused: an order of that id is working"});
    EXPECT_EQ(matcher.size(), 1u);
}

TEST_F(OrderMatcherTest, ARefusedModifyKeepsTheOrdersTerms) {
    on_quote(1000, 1005);
    add(limit("b1", OrderSide::Buy, 1000, 990));
    add(make("up", OrderSide::Buy, OrderType::StopMarket, 1000, std::nullopt, 1010));
    std::vector<MatchEvent> out;

    EXPECT_EQ(matcher.modify(*ClientOrderId::from("b1"), Quantity(0, 3), std::nullopt, std::nullopt, out).error(), scoof::sim::MatchRefusal::nothing_to_fill);
    EXPECT_EQ(matcher.find(*ClientOrderId::from("b1"))->leaves, Quantity(1000, 3));
    // A limit order has no trigger to move.
    EXPECT_EQ(matcher.modify(*ClientOrderId::from("b1"), std::nullopt, std::nullopt, Price(980, 1), out).error(), scoof::sim::MatchRefusal::prices_unfit);
    // A trigger the ask has reached already.
    EXPECT_EQ(matcher.modify(*ClientOrderId::from("up"), std::nullopt, std::nullopt, Price(1005, 1), out).error(), scoof::sim::MatchRefusal::trigger_reached);
    EXPECT_EQ(matcher.find(*ClientOrderId::from("up"))->trigger_price(), Price(1010, 1));
    EXPECT_TRUE(out.empty());
}

TEST(TouchFillTest, IsNamedBothWays) {
    using scoof::sim::TouchFill;
    for (const TouchFill touch: {TouchFill::Never, TouchFill::Queue, TouchFill::Always}) {
        EXPECT_EQ(scoof::sim::parse_touch_fill(to_string(touch)), touch);
    }
    EXPECT_EQ(std::format("{}", TouchFill::Queue), "queue");
    EXPECT_FALSE(scoof::sim::parse_touch_fill("Queue"));
}
