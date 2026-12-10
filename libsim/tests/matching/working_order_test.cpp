// Tests for WorkingOrder: an order's type and prices as the state the matcher first works it in.

#include <gtest/gtest.h>

#include <expected>
#include <optional>

#include "sim/matching/MatchRefusal.h"
#include "sim/matching/WorkingOrder.h"

namespace {
    using scoof::ClientOrderId;
    using scoof::OrderSide;
    using scoof::OrderType;
    using scoof::Price;
    using scoof::Quantity;
    using scoof::TimeInForce;
    using scoof::sim::MatchRefusal;
    using scoof::sim::WorkingOrder;

    const ClientOrderId ID = *ClientOrderId::from("o1");
    const Quantity ONE = Quantity(1000, 3);
    const Price PRICE = Price(995, 1);
    const Price TRIGGER = Price(990, 1);

    std::expected<WorkingOrder, MatchRefusal> of(const OrderType type, const std::optional<Price> price, const std::optional<Price> trigger, const bool post_only = false) {
        return WorkingOrder::from(ID, OrderSide::Sell, type, ONE, price, trigger, TimeInForce::GoodTillCancel, post_only);
    }
}

TEST(WorkingOrderTest, EachTypeStartsInItsState) {
    const auto market = of(OrderType::Market, std::nullopt, std::nullopt);
    ASSERT_TRUE(market);
    EXPECT_EQ(market->state, WorkingOrder::State(WorkingOrder::Taking{}));
    EXPECT_EQ(market->id, ID);
    EXPECT_EQ(market->side, OrderSide::Sell);
    EXPECT_EQ(market->leaves, ONE);

    const auto limit = of(OrderType::Limit, PRICE, std::nullopt, true);
    ASSERT_TRUE(limit);
    EXPECT_EQ(limit->state, WorkingOrder::State(WorkingOrder::Resting{.price = PRICE, .post_only = true}));

    const auto stop_market = of(OrderType::StopMarket, std::nullopt, TRIGGER);
    ASSERT_TRUE(stop_market);
    EXPECT_EQ(stop_market->state, WorkingOrder::State(WorkingOrder::Waiting{.trigger = TRIGGER}));

    const auto stop_limit = of(OrderType::StopLimit, PRICE, TRIGGER, true);
    ASSERT_TRUE(stop_limit);
    EXPECT_EQ(stop_limit->state, WorkingOrder::State(WorkingOrder::Waiting{.trigger = TRIGGER, .limit = PRICE, .post_only = true}));
}

TEST(WorkingOrderTest, PricesThatDoNotFitTheTypeAreRefused) {
    EXPECT_EQ(of(OrderType::Market, PRICE, std::nullopt).error(), MatchRefusal::prices_unfit);
    EXPECT_EQ(of(OrderType::Market, std::nullopt, TRIGGER).error(), MatchRefusal::prices_unfit);
    EXPECT_EQ(of(OrderType::Limit, std::nullopt, std::nullopt).error(), MatchRefusal::prices_unfit);
    EXPECT_EQ(of(OrderType::Limit, PRICE, TRIGGER).error(), MatchRefusal::prices_unfit);
    EXPECT_EQ(of(OrderType::StopMarket, PRICE, TRIGGER).error(), MatchRefusal::prices_unfit);
    EXPECT_EQ(of(OrderType::StopLimit, std::nullopt, TRIGGER).error(), MatchRefusal::prices_unfit);
    EXPECT_EQ(of(OrderType::StopLimit, PRICE, std::nullopt).error(), MatchRefusal::prices_unfit);
}

TEST(WorkingOrderTest, PostOnlyCountsOnlyWithAPrice) {
    // A market order takes the market's price: post-only would mean nothing for it.
    const auto market = of(OrderType::Market, std::nullopt, std::nullopt, true);
    ASSERT_TRUE(market);
    EXPECT_EQ(market->state, WorkingOrder::State(WorkingOrder::Taking{}));
    const auto stop_market = of(OrderType::StopMarket, std::nullopt, TRIGGER, true);
    ASSERT_TRUE(stop_market);
    EXPECT_EQ(stop_market->state, WorkingOrder::State(WorkingOrder::Waiting{.trigger = TRIGGER}));
}

TEST(WorkingOrderTest, ItsPricesAreThoseOfItsState) {
    const auto stop_limit = of(OrderType::StopLimit, PRICE, TRIGGER);
    ASSERT_TRUE(stop_limit);
    EXPECT_EQ(stop_limit->price(), PRICE);
    EXPECT_EQ(stop_limit->trigger_price(), TRIGGER);

    const auto limit = of(OrderType::Limit, PRICE, std::nullopt);
    ASSERT_TRUE(limit);
    EXPECT_EQ(limit->price(), PRICE);
    EXPECT_EQ(limit->trigger_price(), std::nullopt);

    const auto stop_market = of(OrderType::StopMarket, std::nullopt, TRIGGER);
    ASSERT_TRUE(stop_market);
    EXPECT_EQ(stop_market->price(), std::nullopt);
    EXPECT_EQ(stop_market->trigger_price(), TRIGGER);
}
