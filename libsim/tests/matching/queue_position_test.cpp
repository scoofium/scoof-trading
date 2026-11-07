// Tests for the matcher's queue: that with TouchFill::Queue a resting order joins the back of
// what its price shows, moves up as trades take what is ahead, and fills from what they leave.

#include <gtest/gtest.h>

#include <chrono>
#include <cstdint>
#include <format>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "model/book/BookSide.h"
#include "model/book/OrderBookDelta.h"
#include "model/book/OrderBookDeltas.h"
#include "model/domain/Identifier.h"
#include "model/domain/Price.h"
#include "model/domain/Quantity.h"
#include "model/order/LiquiditySide.h"
#include "model/order/OrderSide.h"
#include "model/order/OrderType.h"
#include "model/tick/AggressorSide.h"
#include "model/tick/QuoteTick.h"
#include "model/tick/TradeTick.h"
#include "sim/matching/MatchFill.h"
#include "sim/matching/MatchingOptions.h"
#include "sim/matching/OrderMatcher.h"
#include "sim/matching/TouchFill.h"
#include "sim/matching/WorkingOrder.h"
#include "support/sim_test_support.h"

namespace {
    using scoof::AggressorSide;
    using scoof::BookSide;
    using scoof::ClientOrderId;
    using scoof::OrderBookDelta;
    using scoof::OrderBookDeltas;
    using scoof::OrderSide;
    using scoof::Price;
    using scoof::Quantity;
    using scoof::sim::MatchEvent;
    using scoof::sim::MatchFill;
    using scoof::sim::OrderMatcher;
    using scoof::sim::TouchFill;
    using scoof::sim::WorkingOrder;
    using scoof::sim::test::btc;
    using namespace std::chrono_literals;

    using Fills = std::vector<std::string>;

    // Prices in tenths, sizes in thousandths, as the BTC perpetual has them.
    class QueuePositionTest: public testing::Test {
    protected:
        // A limit order come to rest, or what it did at once.
        Fills rest(const std::string_view id, const OrderSide side, const std::uint64_t size, const std::int64_t price) {
            std::vector<MatchEvent> out;
            EXPECT_TRUE(matcher.add(WorkingOrder{.id = *ClientOrderId::from(id), .side = side, .type = scoof::OrderType::Limit, .leaves = Quantity<>(size, 3),
                                                 .price = Price<>(price, 1)},
                                    out));
            return fills(out);
        }

        // The top of the book: `bid_size` bid at `bid`, `ask_size` offered at `ask`.
        Fills top(const std::int64_t bid, const std::uint64_t bid_size, const std::int64_t ask, const std::uint64_t ask_size) {
            std::vector<MatchEvent> out;
            matcher.on_quote(scoof::QuoteTick::from(btc(), scoof::Price<>(bid, 1), scoof::Price<>(ask, 1), scoof::Quantity<>(bid_size, 3), scoof::Quantity<>(ask_size, 3), 0ms, 0ms).value(), out);
            return fills(out);
        }

        // A trade of `size` at `price`, by a seller unless said.
        Fills traded(const std::int64_t price, const std::uint64_t size, const AggressorSide aggressor = AggressorSide::Seller) {
            std::vector<MatchEvent> out;
            matcher.on_trade(*scoof::TradeTick::from(btc(), Price<>(price, 1), Quantity<>(size, 3), aggressor, std::format("t{}", ++_trades), 0ms, 0ms), out);
            return fills(out);
        }

        // What is ahead of the order `id`; nothing if it is not known, or the order is gone.
        std::optional<std::uint64_t> ahead(const std::string_view id) const {
            const WorkingOrder* order = matcher.find(*ClientOrderId::from(id));
            return order != nullptr && order->ahead ? std::optional<std::uint64_t>(order->ahead->raw()) : std::nullopt;
        }

        // As "<id> <quantity>@<price>", every one as a maker.
        static Fills fills(const std::vector<MatchEvent>& events) {
            Fills out;
            for (const auto& event: events) {
                const auto* fill = std::get_if<MatchFill>(&event);
                EXPECT_NE(fill, nullptr);
                if (fill != nullptr) {
                    EXPECT_EQ(fill->liquidity, scoof::LiquiditySide::Maker);
                    out.push_back(std::format("{} {}@{}", fill->id.value(), fill->quantity.raw(), fill->price.raw()));
                }
            }
            return out;
        }

        OrderMatcher matcher{scoof::sim::test::btc_spec(), scoof::sim::MatchingOptions{.touch = TouchFill::Queue}};

    private:
        int _trades = 0;
    };
}

TEST_F(QueuePositionTest, AnOrderJoinsTheBackAndFillsFromWhatTradesLeave) {
    top(1000, 5000, 1005, 5000);
    EXPECT_TRUE(rest("b1", OrderSide::Buy, 2000, 1000).empty());
    EXPECT_EQ(ahead("b1"), 5000u); // behind all the bid showed

    EXPECT_TRUE(traded(1000, 3000).empty()); // all of it to those ahead
    EXPECT_EQ(ahead("b1"), 2000u);
    EXPECT_EQ(traded(1000, 3000), Fills{"b1 1000@1000"}); // two thousand to those ahead, the rest to it
    EXPECT_EQ(ahead("b1"), 0u);
    EXPECT_EQ(traded(1000, 5000), Fills{"b1 1000@1000"}); // first now: no more than it has left
    EXPECT_EQ(matcher.size(), 0u);
}

TEST_F(QueuePositionTest, AnOrderThatBettersTheBestStandsFirst) {
    top(1000, 5000, 1005, 5000);
    rest("b1", OrderSide::Buy, 2000, 1002); // inside the spread
    EXPECT_EQ(ahead("b1"), 0u);
    EXPECT_EQ(traded(1002, 500), Fills{"b1 500@1002"});

    rest("s1", OrderSide::Sell, 1000, 1004);
    EXPECT_EQ(ahead("s1"), 0u);
    EXPECT_EQ(traded(1004, 3000, AggressorSide::Buyer), Fills{"s1 1000@1004"});
}

TEST_F(QueuePositionTest, OnlyTradesThatTookFromItsSideMoveIt) {
    top(1000, 5000, 1005, 5000);
    rest("b1", OrderSide::Buy, 1000, 1000);
    EXPECT_TRUE(traded(1000, 9000, AggressorSide::Buyer).empty()); // a buyer took from the asks
    EXPECT_EQ(ahead("b1"), 5000u);
    // One that does not say who took is taken as having.
    EXPECT_EQ(traded(1000, 5500, AggressorSide::NoAggressor), Fills{"b1 500@1000"});

    rest("s1", OrderSide::Sell, 1000, 1005);
    EXPECT_TRUE(traded(1005, 9000, AggressorSide::Seller).empty());
    EXPECT_EQ(ahead("s1"), 5000u);
}

TEST_F(QueuePositionTest, WhatIsAheadIsNeverMoreThanThePriceShows) {
    top(1000, 5000, 1005, 5000);
    rest("b1", OrderSide::Buy, 1000, 1000);
    top(1000, 1200, 1005, 5000); // orders ahead of it were pulled
    EXPECT_EQ(ahead("b1"), 1200u);
    top(1000, 9000, 1005, 5000); // others joined, behind it
    EXPECT_EQ(ahead("b1"), 1200u);
    EXPECT_EQ(traded(1000, 1500), Fills{"b1 300@1000"});
}

TEST_F(QueuePositionTest, APriceBehindTheBestHasNoQueueKnownUntilTheMarketShowsIt) {
    top(1000, 5000, 1005, 5000);
    rest("b1", OrderSide::Buy, 1000, 990); // deeper than the quotes tell
    EXPECT_FALSE(ahead("b1"));
    EXPECT_TRUE(traded(990, 9000).empty()); // at its price, but its place is not known

    top(990, 4000, 995, 5000); // the bid falls to it
    EXPECT_EQ(ahead("b1"), 4000u);
    EXPECT_EQ(traded(990, 4500), Fills{"b1 500@990"});
}

TEST_F(QueuePositionTest, WithTheBookEveryPricesQueueIsKnown) {
    // Bids of 5.000 at 100.0 and 7.000 at 99.0, 5.000 offered at 100.5.
    matcher.on_book(*OrderBookDeltas::from(btc(), 1, 3,
                                           {OrderBookDelta::update(BookSide::Bid, Price<>(1000, 1), Quantity<>(5000, 3)),
                                            OrderBookDelta::update(BookSide::Bid, Price<>(990, 1), Quantity<>(7000, 3)),
                                            OrderBookDelta::update(BookSide::Ask, Price<>(1005, 1), Quantity<>(5000, 3))},
                                           true, 1, 0ms, 0ms));
    top(1000, 5000, 1005, 5000);
    rest("b1", OrderSide::Buy, 1000, 990);
    EXPECT_EQ(ahead("b1"), 7000u); // as the book shows that level
    rest("b2", OrderSide::Buy, 1000, 995);
    EXPECT_EQ(ahead("b2"), 0u); // a price with no level, between two the book has: alone there

    // The level shrinks below its place: it moves up with it.
    matcher.on_book(*OrderBookDeltas::from(btc(), 1, 3, {OrderBookDelta::update(BookSide::Bid, Price<>(990, 1), Quantity<>(2500, 3))}, false, 2, 0ms, 0ms));
    EXPECT_EQ(ahead("b1"), 2500u);
}

TEST_F(QueuePositionTest, APricePastTheBooksLastLevelHasNoQueueKnownUntilTheBookReachesIt) {
    // Bids of 5.000 at 100.0 and 7.000 at 99.0, 5.000 offered at 100.5: all that was recorded.
    matcher.on_book(*OrderBookDeltas::from(btc(), 1, 3,
                                           {OrderBookDelta::update(BookSide::Bid, Price<>(1000, 1), Quantity<>(5000, 3)),
                                            OrderBookDelta::update(BookSide::Bid, Price<>(990, 1), Quantity<>(7000, 3)),
                                            OrderBookDelta::update(BookSide::Ask, Price<>(1005, 1), Quantity<>(5000, 3))},
                                           true, 1, 0ms, 0ms));
    top(1000, 5000, 1005, 5000);
    rest("b1", OrderSide::Buy, 1000, 985); // deeper than the book tells: what rests there is not known
    rest("s1", OrderSide::Sell, 1000, 1010);
    EXPECT_FALSE(ahead("b1"));
    EXPECT_FALSE(ahead("s1"));
    EXPECT_TRUE(traded(985, 9000).empty()); // at its price, but its place is not known

    // The book shows its price: it joins the back of what is there.
    matcher.on_book(*OrderBookDeltas::from(btc(), 1, 3, {OrderBookDelta::update(BookSide::Bid, Price<>(985, 1), Quantity<>(3000, 3))}, false, 2, 0ms, 0ms));
    EXPECT_EQ(ahead("b1"), 3000u);
    // And one past the other's, which is then within the levels, with nothing at it.
    matcher.on_book(*OrderBookDeltas::from(btc(), 1, 3, {OrderBookDelta::update(BookSide::Ask, Price<>(1015, 1), Quantity<>(2000, 3))}, false, 3, 0ms, 0ms));
    EXPECT_EQ(ahead("s1"), 0u);
}

TEST_F(QueuePositionTest, OrdersOfOnePriceAreFilledInTheOrderTheyCame) {
    top(1000, 2000, 1005, 5000);
    rest("b1", OrderSide::Buy, 1000, 1000);
    rest("b2", OrderSide::Buy, 1000, 1000);
    // 2.000 to those ahead of both; of the half left, the first has it.
    EXPECT_EQ(traded(1000, 2500), Fills{"b1 500@1000"});
    // The next trade fills the first, and the second only from what that leaves.
    EXPECT_EQ(traded(1000, 1200), (Fills{"b1 500@1000", "b2 700@1000"}));
    EXPECT_EQ(traded(1000, 9000), Fills{"b2 300@1000"});
}

TEST_F(QueuePositionTest, ATradeThroughItsPriceFillsItWholeWhateverIsAhead) {
    top(1000, 5000, 1005, 5000);
    rest("b1", OrderSide::Buy, 2000, 1000);
    EXPECT_EQ(traded(999, 100), Fills{"b1 2000@1000"}); // below its bid: all at its price went
}

TEST_F(QueuePositionTest, AnOrderThatMovesOrGrowsJoinsTheBackAgain) {
    top(1000, 5000, 1005, 5000);
    rest("b1", OrderSide::Buy, 2000, 1000);
    traded(1000, 4000);
    EXPECT_EQ(ahead("b1"), 1000u);
    top(1000, 6000, 1005, 5000);

    // Made smaller, it keeps its place.
    std::vector<MatchEvent> out;
    const auto id = *ClientOrderId::from("b1");
    ASSERT_TRUE(matcher.modify(id, Quantity<>(1500, 3), std::nullopt, std::nullopt, out));
    EXPECT_EQ(ahead("b1"), 1000u);
    // Made larger, it gives it up, for the back of what the price shows now.
    ASSERT_TRUE(matcher.modify(id, Quantity<>(1800, 3), std::nullopt, std::nullopt, out));
    EXPECT_EQ(ahead("b1"), 6000u);
    // Moved to a price that betters the best, it is first there.
    ASSERT_TRUE(matcher.modify(id, std::nullopt, Price<>(1002, 1), std::nullopt, out));
    EXPECT_EQ(ahead("b1"), 0u);
    EXPECT_TRUE(out.empty());
}

TEST_F(QueuePositionTest, WithoutTheQueueATouchFillsNothingOrAsIfFirst) {
    matcher = OrderMatcher(scoof::sim::test::btc_spec());
    top(1000, 5000, 1005, 5000);
    rest("b1", OrderSide::Buy, 1000, 1000);
    EXPECT_TRUE(traded(1000, 9000).empty()); // never on a touch, by default

    matcher = OrderMatcher(scoof::sim::test::btc_spec(), scoof::sim::MatchingOptions{.touch = TouchFill::Always});
    top(1000, 5000, 1005, 5000);
    rest("b1", OrderSide::Buy, 1000, 1000);
    EXPECT_EQ(traded(1000, 400), Fills{"b1 400@1000"}); // as if nothing stood ahead
}
