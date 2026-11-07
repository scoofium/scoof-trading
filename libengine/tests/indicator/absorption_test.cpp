// Tests for Absorption: that it tells how much traded into the best level of each side of a
// book while the level held, and how much of that the level did not lose.

#include <gtest/gtest.h>

#include <chrono>
#include <cstdint>

#include "engine/indicator/Absorption.h"
#include "engine/indicator/AbsorptionSide.h"
#include "engine/indicator/AbsorptionValue.h"
#include "engine/indicator/FlowEvent.h"
#include "engine/indicator/Inputs.h"
#include "model/domain/InstrumentId.h"
#include "model/domain/Price.h"
#include "model/domain/Quantity.h"
#include "model/tick/AggressorSide.h"
#include "model/tick/QuoteTick.h"
#include "model/tick/TradeTick.h"

namespace {
    using scoof::AggressorSide;
    using scoof::Price;
    using scoof::indicator::Absorption;
    using scoof::indicator::AbsorptionSide;
    using scoof::indicator::FlowEvent;
    using namespace std::chrono_literals;

    // Prices in cents.
    Price<> at(const std::int64_t cents) {
        return Price<>(cents, 2);
    }

    // The book's top: `bid_size` at 100.00, `ask_size` at 100.01.
    FlowEvent top(const double bid_size, const double ask_size, const std::chrono::milliseconds ts) {
        return FlowEvent::quote(at(10000), bid_size, at(10001), ask_size, ts);
    }

    FlowEvent sell(const std::int64_t cents, const double size, const std::chrono::milliseconds ts) {
        return FlowEvent::trade(at(cents), size, AggressorSide::Seller, ts);
    }

    FlowEvent buy(const std::int64_t cents, const double size, const std::chrono::milliseconds ts) {
        return FlowEvent::trade(at(cents), size, AggressorSide::Buyer, ts);
    }
}

TEST(AbsorptionTest, IsReadyFromTheFirstQuoteAndCountsNothingBefore) {
    Absorption absorption(10s);
    EXPECT_FALSE(absorption.ready());
    absorption.update(sell(10000, 5.0, 1s)); // no level is known yet
    EXPECT_FALSE(absorption.ready());
    EXPECT_EQ(absorption.value().bid.absorbed, 0.0);

    absorption.update(top(50.0, 40.0, 2s));
    EXPECT_TRUE(absorption.ready());
    EXPECT_EQ(absorption.value().bid.level, at(10000));
    EXPECT_EQ(absorption.value().ask.level, at(10001));
    EXPECT_EQ(absorption.value().bid.shown, 50.0); // what is displayed, nothing having met it
    EXPECT_EQ(absorption.value().bid.absorbed, 0.0);
    EXPECT_EQ(absorption.value().bid.ratio(), 0.0);
    EXPECT_EQ(absorption.window(), 10s);
}

TEST(AbsorptionTest, SellingIntoABidThatIsPutBackIsAbsorbed) {
    Absorption absorption(10s);
    absorption.update(top(50.0, 40.0, 1s));
    // 80 sold into a bid that showed 50, and still shows 45: it lost 5, and kept 75.
    absorption.update(sell(10000, 30.0, 2s));
    absorption.update(top(48.0, 40.0, 2100ms));
    absorption.update(sell(10000, 50.0, 3s));
    absorption.update(top(45.0, 40.0, 3100ms));

    const AbsorptionSide& bid = absorption.value().bid;
    EXPECT_EQ(bid.level, at(10000));
    EXPECT_DOUBLE_EQ(bid.absorbed, 80.0);
    EXPECT_DOUBLE_EQ(bid.shown, 50.0); // before the first of them
    EXPECT_DOUBLE_EQ(bid.refilled, 75.0);
    EXPECT_DOUBLE_EQ(bid.ratio(), 1.6); // it took more than it showed, and stands
    EXPECT_EQ(absorption.value().ask.absorbed, 0.0); // the other side is untouched
}

TEST(AbsorptionTest, ALevelThatOnlyLosesWhatTradesHasPutNothingBack) {
    Absorption absorption(10s);
    absorption.update(top(50.0, 40.0, 1s));
    absorption.update(sell(10000, 20.0, 2s));
    absorption.update(top(30.0, 40.0, 2100ms)); // it lost just what traded
    EXPECT_DOUBLE_EQ(absorption.value().bid.absorbed, 20.0);
    EXPECT_DOUBLE_EQ(absorption.value().bid.refilled, 0.0);

    // Orders pulled besides: it lost more than traded, which is no less than nothing put back.
    absorption.update(top(10.0, 40.0, 2200ms));
    EXPECT_DOUBLE_EQ(absorption.value().bid.refilled, 0.0);
    EXPECT_DOUBLE_EQ(absorption.value().bid.absorbed, 20.0);
}

TEST(AbsorptionTest, BuyingIntoTheAskIsCountedThere) {
    Absorption absorption(10s);
    absorption.update(top(50.0, 40.0, 1s));
    absorption.update(buy(10001, 25.0, 2s));
    absorption.update(top(50.0, 40.0, 2100ms)); // all of it put back
    EXPECT_DOUBLE_EQ(absorption.value().ask.absorbed, 25.0);
    EXPECT_DOUBLE_EQ(absorption.value().ask.refilled, 25.0);
    EXPECT_EQ(absorption.value().bid.absorbed, 0.0);
}

TEST(AbsorptionTest, OnlyTradesAtTheBestPriceByTheOtherSideCount) {
    Absorption absorption(10s);
    absorption.update(top(50.0, 40.0, 1s));
    absorption.update(sell(9999, 10.0, 2s));  // through the bid: not at it
    absorption.update(buy(10000, 10.0, 2s));  // a buyer at the bid's price is not selling into it
    absorption.update(sell(10001, 10.0, 2s)); // a seller at the ask's price
    absorption.update(buy(10002, 10.0, 2s));  // beyond the ask
    EXPECT_EQ(absorption.value().bid.absorbed, 0.0);
    EXPECT_EQ(absorption.value().ask.absorbed, 0.0);

    // A trade that does not say who took is taken by where it traded.
    absorption.update(FlowEvent::trade(at(10000), 3.0, AggressorSide::NoAggressor, 3s));
    absorption.update(FlowEvent::trade(at(10001), 4.0, AggressorSide::NoAggressor, 3s));
    EXPECT_DOUBLE_EQ(absorption.value().bid.absorbed, 3.0);
    EXPECT_DOUBLE_EQ(absorption.value().ask.absorbed, 4.0);
}

TEST(AbsorptionTest, ALevelThatGivesWayStartsOver) {
    Absorption absorption(10s);
    absorption.update(top(50.0, 40.0, 1s));
    absorption.update(sell(10000, 30.0, 2s));
    absorption.update(buy(10001, 12.0, 2s));
    EXPECT_DOUBLE_EQ(absorption.value().bid.absorbed, 30.0);

    // The bid falls to 99.99: the level did not hold. The ask, unchanged, keeps its count.
    absorption.update(FlowEvent::quote(at(9999), 70.0, at(10001), 40.0, 3s));
    EXPECT_EQ(absorption.value().bid.level, at(9999));
    EXPECT_EQ(absorption.value().bid.absorbed, 0.0);
    EXPECT_DOUBLE_EQ(absorption.value().bid.shown, 70.0);
    EXPECT_DOUBLE_EQ(absorption.value().ask.absorbed, 12.0);

    // A bid bettered starts over as well: it is another level.
    absorption.update(sell(9999, 5.0, 4s));
    absorption.update(FlowEvent::quote(at(10000), 20.0, at(10001), 40.0, 5s));
    EXPECT_EQ(absorption.value().bid.absorbed, 0.0);
}

TEST(AbsorptionTest, TradesOlderThanTheWindowAreForgotten) {
    Absorption absorption(10s);
    absorption.update(top(50.0, 40.0, 1s));
    absorption.update(sell(10000, 30.0, 2s));
    absorption.update(top(45.0, 40.0, 3s));
    absorption.update(sell(10000, 10.0, 8s));
    EXPECT_DOUBLE_EQ(absorption.value().bid.absorbed, 40.0);
    EXPECT_DOUBLE_EQ(absorption.value().bid.shown, 50.0);

    // At 12s the trade of 2s is still within ten seconds; any event moves the time on.
    absorption.update(top(45.0, 40.0, 12s));
    EXPECT_DOUBLE_EQ(absorption.value().bid.absorbed, 40.0);
    absorption.update(top(45.0, 40.0, 12001ms));
    EXPECT_DOUBLE_EQ(absorption.value().bid.absorbed, 10.0);
    EXPECT_DOUBLE_EQ(absorption.value().bid.shown, 45.0); // before the oldest still counted
    EXPECT_DOUBLE_EQ(absorption.value().bid.refilled, 10.0);

    absorption.update(top(45.0, 40.0, 30s));
    EXPECT_EQ(absorption.value().bid.absorbed, 0.0);
    EXPECT_DOUBLE_EQ(absorption.value().bid.shown, 45.0);
}

TEST(AbsorptionTest, BeyondItsCapacityTheOldestTradesGoEarly) {
    Absorption absorption(1h, 2);
    absorption.update(top(50.0, 40.0, 1s));
    absorption.update(sell(10000, 1.0, 2s));
    absorption.update(sell(10000, 2.0, 3s));
    absorption.update(sell(10000, 4.0, 4s));
    EXPECT_DOUBLE_EQ(absorption.value().bid.absorbed, 6.0); // the first, of 1, was dropped
}

TEST(AbsorptionTest, ResetStartsItOver) {
    Absorption absorption(10s);
    absorption.update(top(50.0, 40.0, 1s));
    absorption.update(sell(10000, 30.0, 2s));
    absorption.reset();
    EXPECT_FALSE(absorption.ready());
    EXPECT_EQ(absorption.value(), scoof::indicator::AbsorptionValue{});
    absorption.update(sell(10000, 30.0, 3s));
    EXPECT_EQ(absorption.value().bid.absorbed, 0.0);
}

TEST(AbsorptionTest, IsFedTheModelsTicks) {
    const auto instrument = *scoof::InstrumentId::from("BTCUSDT-LINEAR.BYBIT");
    const auto quote = scoof::QuoteTick::from(instrument, scoof::Price<>(10000, 2), scoof::Price<>(10001, 2), scoof::Quantity<>(50000, 3), scoof::Quantity<>(40000, 3), 1s, 1s).value();
    const auto trade = *scoof::TradeTick::from(instrument, at(10000), scoof::Quantity<>(30000, 3), AggressorSide::Seller, "t1", 2s, 2s);

    const FlowEvent top_of_book = scoof::indicator::input::flow(quote);
    EXPECT_EQ(top_of_book.kind, FlowEvent::Kind::Quote);
    EXPECT_EQ(top_of_book.bid, at(10000));
    EXPECT_DOUBLE_EQ(top_of_book.ask_size, 40.0);
    EXPECT_EQ(top_of_book.ts, 1s);
    const FlowEvent traded = scoof::indicator::input::flow(trade);
    EXPECT_EQ(traded.kind, FlowEvent::Kind::Trade);
    EXPECT_DOUBLE_EQ(traded.size, 30.0);
    EXPECT_EQ(traded.aggressor, AggressorSide::Seller);

    Absorption absorption(10s);
    absorption.update(top_of_book);
    absorption.update(traded);
    EXPECT_DOUBLE_EQ(absorption.value().bid.absorbed, 30.0);
    EXPECT_DOUBLE_EQ(absorption.value().bid.shown, 50.0);
}
