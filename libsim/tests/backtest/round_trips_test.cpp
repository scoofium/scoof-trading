// Tests for round_trips(): that a run's fills are told as the trades they made, each from a
// position's opening to its close.

#include <gtest/gtest.h>

#include <chrono>
#include <cstdint>
#include <format>
#include <vector>

#include "model/domain/Identifier.h"
#include "model/domain/InstrumentId.h"
#include "model/domain/Money.h"
#include "model/domain/Price.h"
#include "model/domain/Quantity.h"
#include "model/order/OrderSide.h"
#include "model/order/event/OrderFilled.h"
#include "model/position/PositionSide.h"
#include "sim/backtest/RoundTrip.h"
#include "sim/backtest/RoundTrips.h"
#include "support/sim_test_support.h"

namespace {
    using scoof::Money;
    using scoof::OrderFilled;
    using scoof::OrderSide;
    using scoof::PositionSide;
    using scoof::Price;
    using scoof::Quantity;
    using scoof::sim::round_trips;
    using scoof::sim::RoundTrip;
    using scoof::sim::test::btc;
    using scoof::sim::test::usdt;
    using namespace std::chrono_literals;

    // A fill of the BTC perpetual: `size` thousandths at `price` whole dollars, charged
    // `commission` whole USDT, `at` seconds.
    OrderFilled fill(const OrderSide side, const std::uint64_t size, const std::int64_t price, const std::int64_t commission, const int at,
                     const scoof::InstrumentId& instrument = btc()) {
        static int next = 0;
        ++next;
        return OrderFilled{.client_order_id = *scoof::ClientOrderId::from(std::format("o{}", next)),
                           .venue_order_id = *scoof::VenueOrderId::from(std::format("v{}", next)),
                           .instrument_id = instrument,
                           .trade_id = *scoof::TradeId::from(std::format("t{}", next)),
                           .side = side,
                           .last_quantity = Quantity(size, 3),
                           .last_price = Price(price * 10, 1),
                           .commission = Money(commission * 100000000, 8),
                           .commission_currency = usdt(),
                           .ts_venue = std::chrono::seconds(at),
                           .ts_local = std::chrono::seconds(at)};
    }

    // A fill of the BTC pair: `size` millionths at `price` whole dollars, charged `commission`
    // hundred-millionths of `currency`, `at` seconds.
    OrderFilled spot_fill(const OrderSide side, const std::uint64_t size, const std::int64_t price, const std::int64_t commission, const scoof::Currency& currency,
                          const int at) {
        OrderFilled made = fill(side, 0, price, 0, at, scoof::sim::test::btc_spot());
        made.last_quantity = Quantity(size, 6);
        made.commission = Money(commission, 8);
        made.commission_currency = currency;
        return made;
    }

    Money dollars(const std::int64_t whole) {
        return Money(whole * 10000, 4); // as a position of the perpetual counts its profit
    }
}

TEST(RoundTripsTest, ATradeThereAndBackIsOneTrip) {
    const std::vector<OrderFilled> fills{fill(OrderSide::Buy, 1000, 65000, 1, 1), fill(OrderSide::Sell, 1000, 65010, 1, 5)};
    const std::vector<RoundTrip> trips = round_trips(fills, scoof::sim::test::instruments());
    ASSERT_EQ(trips.size(), 1u);
    const RoundTrip& trip = trips[0];
    EXPECT_EQ(trip.instrument, btc());
    EXPECT_EQ(trip.side, PositionSide::Long);
    EXPECT_EQ(trip.quantity, Quantity(1000, 3));
    EXPECT_EQ(trip.opened, 1s);
    EXPECT_EQ(trip.closed, 5s);
    EXPECT_EQ(trip.duration(), 4s);
    EXPECT_DOUBLE_EQ(trip.entry_price, 65000.0);
    EXPECT_DOUBLE_EQ(trip.exit_price, 65010.0);
    EXPECT_EQ(trip.profit, dollars(10));
    EXPECT_EQ(trip.commission, Money(200000000, 8));
    ASSERT_TRUE(trip.net());
    EXPECT_EQ(*trip.net(), Money(800000000, 8)); // at the finer of the two precisions
    EXPECT_EQ(trip.fills, 2u);
    EXPECT_FALSE(trip.open);
}

TEST(RoundTripsTest, AShortMakesMoneyAsThePriceFalls) {
    const std::vector<OrderFilled> fills{fill(OrderSide::Sell, 500, 65000, 0, 1), fill(OrderSide::Buy, 500, 64980, 0, 2)};
    const auto trips = round_trips(fills, scoof::sim::test::instruments());
    ASSERT_EQ(trips.size(), 1u);
    EXPECT_EQ(trips[0].side, PositionSide::Short);
    EXPECT_EQ(trips[0].profit, dollars(10)); // 20 a coin on half a coin
}

TEST(RoundTripsTest, AddingAndReducingStayOneTrip) {
    const std::vector<OrderFilled> fills{
        fill(OrderSide::Buy, 1000, 65000, 1, 1),
        fill(OrderSide::Buy, 1000, 65020, 1, 2),  // added: in at 65010 on average
        fill(OrderSide::Sell, 500, 65030, 1, 3),  // part out
        fill(OrderSide::Sell, 1500, 65050, 1, 4), // the rest
    };
    const auto trips = round_trips(fills, scoof::sim::test::instruments());
    ASSERT_EQ(trips.size(), 1u);
    const RoundTrip& trip = trips[0];
    EXPECT_EQ(trip.quantity, Quantity(2000, 3)); // the most it held
    EXPECT_DOUBLE_EQ(trip.entry_price, 65010.0);
    EXPECT_DOUBLE_EQ(trip.exit_price, 65045.0); // 0.5 at 65030 and 1.5 at 65050
    EXPECT_EQ(trip.profit, dollars(70));        // 35 a coin on two
    EXPECT_EQ(trip.commission, Money(400000000, 8));
    EXPECT_EQ(trip.fills, 4u);
    EXPECT_EQ(trip.closed, 4s);
    EXPECT_FALSE(trip.open);
}

TEST(RoundTripsTest, AReversalEndsOneTripAndBeginsTheNextSharingItsCommission) {
    const std::vector<OrderFilled> fills{
        fill(OrderSide::Buy, 1000, 65000, 1, 1),
        fill(OrderSide::Sell, 3000, 65010, 3, 2), // one closes the long, two open a short
        fill(OrderSide::Buy, 2000, 65000, 2, 3),
    };
    const auto trips = round_trips(fills, scoof::sim::test::instruments());
    ASSERT_EQ(trips.size(), 2u);
    EXPECT_EQ(trips[0].side, PositionSide::Long);
    EXPECT_EQ(trips[0].profit, dollars(10));
    EXPECT_EQ(trips[0].commission, Money(200000000, 8)); // its own, and a third of the reversal's
    EXPECT_EQ(trips[0].closed, 2s);
    EXPECT_FALSE(trips[0].open);

    EXPECT_EQ(trips[1].side, PositionSide::Short);
    EXPECT_EQ(trips[1].quantity, Quantity(2000, 3));
    EXPECT_EQ(trips[1].opened, 2s);
    EXPECT_DOUBLE_EQ(trips[1].entry_price, 65010.0);
    EXPECT_EQ(trips[1].profit, dollars(20));
    EXPECT_EQ(trips[1].commission, Money(400000000, 8)); // two thirds of the reversal's, and its close's
    EXPECT_FALSE(trips[1].open);
}

TEST(RoundTripsTest, APositionLeftIsATripStillOpen) {
    const std::vector<OrderFilled> fills{fill(OrderSide::Buy, 1000, 65000, 1, 1), fill(OrderSide::Sell, 400, 65010, 1, 2)};
    const auto trips = round_trips(fills, scoof::sim::test::instruments());
    ASSERT_EQ(trips.size(), 1u);
    EXPECT_TRUE(trips[0].open);
    EXPECT_EQ(trips[0].profit, dollars(4)); // of what closed
    EXPECT_EQ(trips[0].closed, 2s);         // the last it traded
    EXPECT_DOUBLE_EQ(trips[0].exit_price, 65010.0);

    // One never reduced has left at no price.
    const std::vector<OrderFilled> only{fill(OrderSide::Sell, 1000, 65000, 1, 1)};
    const auto opened = round_trips(only, scoof::sim::test::instruments());
    ASSERT_EQ(opened.size(), 1u);
    EXPECT_TRUE(opened[0].open);
    EXPECT_DOUBLE_EQ(opened[0].exit_price, 0.0);
}

TEST(RoundTripsTest, TripsComeInTheOrderTheyOpenedAndUnknownInstrumentsAreLeftOut) {
    const auto unknown = *scoof::InstrumentId::from("ETHUSDT-LINEAR.BYBIT");
    const std::vector<OrderFilled> fills{
        fill(OrderSide::Buy, 1000, 65000, 0, 1),
        fill(OrderSide::Buy, 1000, 3000, 0, 2, unknown), // of no instrument given
        fill(OrderSide::Sell, 1000, 65010, 0, 3),
        fill(OrderSide::Sell, 1000, 65020, 0, 4),
        fill(OrderSide::Buy, 1000, 65000, 0, 5),
    };
    const auto trips = round_trips(fills, scoof::sim::test::instruments());
    ASSERT_EQ(trips.size(), 2u);
    EXPECT_EQ(trips[0].opened, 1s);
    EXPECT_EQ(trips[1].opened, 4s);
    EXPECT_TRUE(round_trips({}, scoof::sim::test::instruments()).empty());
}

TEST(RoundTripsTest, APairsFeeInTheCoinItBoughtIsCountedAtTheFillsPrice) {
    scoof::Instruments instruments;
    instruments.add(scoof::sim::test::spot_pair());
    const std::vector<OrderFilled> fills{
        spot_fill(OrderSide::Buy, 100000, 65000, 10000, scoof::sim::test::btc_coin(), 1), // 0.1 BTC, charged 0.0001 BTC of it
        spot_fill(OrderSide::Sell, 99900, 66000, 659340000, usdt(), 2),                   // the 0.0999 left, charged 6.5934 USDT
    };
    const auto trips = round_trips(fills, instruments);
    ASSERT_EQ(trips.size(), 1u);
    EXPECT_FALSE(trips[0].open);
    EXPECT_EQ(trips[0].profit, Money(999000000, 7)); // 0.0999 up by 1000.0
    // The 0.0001 BTC at the 65000.0 it was bought at is 6.5 USDT, and the sale's 6.5934 besides.
    EXPECT_EQ(trips[0].commission, Money(1309340000, 8));
    ASSERT_TRUE(trips[0].net());
    EXPECT_EQ(*trips[0].net(), Money(8680660000, 8)); // what the dollars made: 6593.4 - 6.5934 - 6500.0
}
