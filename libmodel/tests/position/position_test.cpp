// Tests for positions, as fills make them.

#include <gtest/gtest.h>

#include <chrono>
#include <cstdint>
#include <format>
#include <random>
#include <string>
#include <vector>

#include "model/domain/Identifier.h"
#include "model/position/Position.h"
#include "model/position/PositionError.h"
#include "model/position/PositionSide.h"

namespace {
    using scoof::Commission;
    using scoof::Money;
    using scoof::OrderSide;
    using scoof::Position;
    using scoof::PositionError;
    using scoof::PositionSide;
    using scoof::Price;
    using scoof::Quantity;
    using namespace std::chrono_literals;

    constexpr auto BTCUSDT = *scoof::InstrumentId::from("BTCUSDT-LINEAR.BYBIT");
    const auto USDT = *scoof::Currency::from(2, "USDT");
    const auto BTC = *scoof::Currency::from(8, "BTC");

    // Prices at 0.01, whole contracts: money at 0.01.
    constexpr Price<> px(const std::int64_t raw) {
        return Price<>(raw, 2);
    }

    constexpr Quantity<> qty(const std::uint64_t raw) {
        return Quantity<>(raw, 0);
    }

    constexpr Money<> usd(const std::int64_t raw) {
        return Money<>(raw, 2);
    }

    scoof::OrderFilled fill(const OrderSide side, const std::uint64_t quantity, const std::int64_t price, const std::chrono::milliseconds ts = 1ms) {
        static int trades = 0;
        return {.client_order_id = *scoof::ClientOrderId::from("o"), .venue_order_id = *scoof::VenueOrderId::from("v"), .instrument_id = BTCUSDT,
                .trade_id = *scoof::TradeId::from("t" + std::to_string(++trades)), .side = side, .last_quantity = qty(quantity), .last_price = px(price),
                .commission = usd(0), .commission_currency = USDT, .ts_event = ts};
    }

    scoof::OrderFilled buy(const std::uint64_t quantity, const std::int64_t price, const std::chrono::milliseconds ts = 1ms) {
        return fill(OrderSide::Buy, quantity, price, ts);
    }

    scoof::OrderFilled sell(const std::uint64_t quantity, const std::int64_t price, const std::chrono::milliseconds ts = 1ms) {
        return fill(OrderSide::Sell, quantity, price, ts);
    }
}

TEST(Position, StartsFlat) {
    const Position position(BTCUSDT, 2, 0);
    EXPECT_EQ(position.side(), PositionSide::Flat);
    EXPECT_FALSE(position.is_open());
    EXPECT_EQ(position.quantity(), qty(0));
    EXPECT_EQ(position.cost_basis(), usd(0));
    EXPECT_EQ(position.realized_pnl(), usd(0));
    EXPECT_EQ(position.unrealized_pnl(px(100)), usd(0));
    EXPECT_FALSE(position.average_open_price());
    EXPECT_TRUE(position.commissions().empty());
}

TEST(Position, IsReducedByTheOtherSide) {
    Position position(BTCUSDT, 2, 0);
    EXPECT_FALSE(position.reduced_by(OrderSide::Buy));
    EXPECT_FALSE(position.reduced_by(OrderSide::Sell));

    ASSERT_TRUE(position.apply(buy(2, 10000)));
    EXPECT_TRUE(position.reduced_by(OrderSide::Sell));
    EXPECT_FALSE(position.reduced_by(OrderSide::Buy));

    ASSERT_TRUE(position.apply(sell(3, 10000)));
    EXPECT_TRUE(position.reduced_by(OrderSide::Buy));
    EXPECT_FALSE(position.reduced_by(OrderSide::Sell));
}

TEST(Position, BuysOpenALongAtTheirAveragePrice) {
    Position position(BTCUSDT, 2, 0);
    ASSERT_TRUE(position.apply(buy(1, 10000, 5ms)));
    ASSERT_TRUE(position.apply(buy(2, 10001, 6ms)));
    EXPECT_EQ(position.side(), PositionSide::Long);
    EXPECT_EQ(position.quantity(), qty(3));
    EXPECT_EQ(position.cost_basis(), usd(30002));
    EXPECT_EQ(position.average_open_price(), px(10001));
    EXPECT_EQ(position.average_open_price(4), Price<>(1000067, 4));
    EXPECT_EQ(position.ts_opened(), 5ms);
    EXPECT_EQ(position.ts_last(), 6ms);
    EXPECT_EQ(position.fill_count(), 2u);
    EXPECT_EQ(position.unrealized_pnl(px(10100)), usd(298)); // 303.00 - 300.02
}

TEST(Position, ClosingRoundsEachShareButNotTheWhole) {
    Position position(BTCUSDT, 2, 0);
    ASSERT_TRUE(position.apply(buy(1, 10000)));
    ASSERT_TRUE(position.apply(buy(2, 10001)));
    // A third of 300.02 is 100.0066..., taken as 100.01.
    ASSERT_TRUE(position.apply(sell(1, 10100)));
    EXPECT_EQ(position.realized_pnl(), usd(99));
    EXPECT_EQ(position.cost_basis(), usd(20001));
    // The rest takes what is left, so the total is exact: 303.00 - 300.02.
    ASSERT_TRUE(position.apply(sell(2, 10100)));
    EXPECT_EQ(position.side(), PositionSide::Flat);
    EXPECT_EQ(position.cost_basis(), usd(0));
    EXPECT_EQ(position.realized_pnl(), usd(298));
}

TEST(Position, ASellBeyondTheLongReversesIt) {
    Position position(BTCUSDT, 2, 0);
    ASSERT_TRUE(position.apply(buy(2, 10000, 1ms)));
    ASSERT_TRUE(position.apply(sell(5, 10050, 2ms)));
    EXPECT_EQ(position.realized_pnl(), usd(100)); // 2 * 0.50
    EXPECT_EQ(position.side(), PositionSide::Short);
    EXPECT_EQ(position.quantity(), qty(3));
    EXPECT_EQ(position.average_open_price(), px(10050));
    EXPECT_EQ(position.ts_opened(), 2ms);
}

TEST(Position, AShortProfitsAsThePriceFalls) {
    Position position(BTCUSDT, 2, 0);
    ASSERT_TRUE(position.apply(sell(4, 10000)));
    EXPECT_EQ(position.side(), PositionSide::Short);
    EXPECT_EQ(position.cost_basis(), usd(40000));
    EXPECT_EQ(position.unrealized_pnl(px(9900)), usd(400));
    EXPECT_EQ(position.unrealized_pnl(px(10100)), usd(-400));
    ASSERT_TRUE(position.apply(buy(1, 9900)));
    EXPECT_EQ(position.realized_pnl(), usd(100));
    EXPECT_EQ(position.quantity(), qty(3));
    EXPECT_EQ(position.unrealized_pnl(Price<>(990, 1)), std::nullopt); // another precision
}

TEST(Position, CommissionsAreKeptPerCurrency) {
    Position position(BTCUSDT, 2, 0);
    auto first = buy(1, 10000);
    first.commission = usd(5);
    auto second = buy(1, 10000);
    second.commission = Money<>(-25, 3); // a maker rebate, at a finer precision
    auto third = sell(1, 10000);
    third.commission = Money<>(1, 8);
    third.commission_currency = BTC;
    ASSERT_TRUE(position.apply(first));
    ASSERT_TRUE(position.apply(second));
    ASSERT_TRUE(position.apply(third));
    ASSERT_EQ(position.commissions().size(), 2u);
    EXPECT_EQ(position.commissions()[0], (Commission{USDT, Money<>(25, 3)})); // 0.050 - 0.025
    EXPECT_EQ(position.commissions()[1], (Commission{BTC, Money<>(1, 8)}));
}

TEST(Position, BadFillsAreRefused) {
    Position position(BTCUSDT, 2, 0);
    auto other = buy(1, 10000);
    other.instrument_id = *scoof::InstrumentId::from("ETHUSDT-LINEAR.BYBIT");
    EXPECT_EQ(position.apply(other), std::unexpected(PositionError::WrongInstrument));
    EXPECT_EQ(position.apply(buy(0, 10000)), std::unexpected(PositionError::InvalidFill));
    auto finer = buy(1, 10000);
    finer.last_price = Price<>(100000, 3);
    EXPECT_EQ(position.apply(finer), std::unexpected(PositionError::InvalidFill));
    EXPECT_EQ(position.fill_count(), 0u);
}

TEST(Position, TooLargeToHoldIsRefusedWhole) {
    Position position(BTCUSDT, 2, 0);
    ASSERT_TRUE(position.apply(buy(1, 10000)));
    // 9.2e16 contracts at 100.00 cost 9.2e18, far past the 9.2e16 that Money holds at 0.01.
    EXPECT_EQ(position.apply(buy(92'233'720'368'547'758, 10000)), std::unexpected(PositionError::Overflow));
    EXPECT_EQ(position.quantity(), qty(1));
    EXPECT_EQ(position.cost_basis(), usd(10000));
}

TEST(Position, EndingFlatRealizesExactlyWhatWasTraded) {
    // However the fills split, a position that ends flat has made what its sells brought in
    // less what its buys cost: the rounding of each share never adds up.
    std::mt19937_64 random(11);
    for (int run = 0; run < 200; ++run) {
        Position position(BTCUSDT, 2, 0);
        std::int64_t cash = 0; // sells less buys, at 0.01
        std::int64_t held = 0;
        for (int i = 0; i < 30; ++i) {
            const auto side = random() % 2 == 0 ? OrderSide::Buy : OrderSide::Sell;
            const auto size = random() % 7 + 1;
            const auto price = static_cast<std::int64_t>(9000 + random() % 2000);
            ASSERT_TRUE(position.apply(fill(side, size, price)));
            const auto value = static_cast<std::int64_t>(size) * price;
            cash += side == OrderSide::Sell ? value : -value;
            held += side == OrderSide::Buy ? static_cast<std::int64_t>(size) : -static_cast<std::int64_t>(size);
        }
        if (held != 0) {
            const auto price = static_cast<std::int64_t>(9000 + random() % 2000);
            const auto side = held > 0 ? OrderSide::Sell : OrderSide::Buy;
            const auto size = static_cast<std::uint64_t>(held > 0 ? held : -held);
            ASSERT_TRUE(position.apply(fill(side, size, price)));
            cash += held * price;
        }
        ASSERT_FALSE(position.is_open());
        ASSERT_EQ(position.cost_basis(), usd(0)) << "run " << run;
        ASSERT_EQ(position.realized_pnl(), usd(cash)) << "run " << run;
    }
}

TEST(Position, ASnapshotSeedsOne) {
    const auto spec = *scoof::InstrumentSpec::from(BTCUSDT, px(1), qty(1), qty(1));
    // Bybit's entry price is an average, finer than the tick: the cost rounds to 0.01.
    const scoof::PositionSnapshot snapshot{.instrument_id = BTCUSDT, .side = PositionSide::Short, .quantity = qty(3),
                                           .entry_price = Price<>(1000033, 4), .ts_event = 7ms};
    const auto position = Position::from(spec, snapshot);
    ASSERT_TRUE(position);
    EXPECT_EQ(position->side(), PositionSide::Short);
    EXPECT_EQ(position->quantity(), qty(3));
    EXPECT_EQ(position->cost_basis(), usd(30001)); // 300.0099 rounded
    EXPECT_EQ(position->realized_pnl(), usd(0));
    EXPECT_EQ(position->ts_opened(), 7ms);
    EXPECT_TRUE(position->matches(snapshot));

    auto flat = snapshot;
    flat.side = PositionSide::Flat;
    flat.quantity = qty(0);
    flat.entry_price.reset();
    ASSERT_TRUE(Position::from(spec, flat));
    EXPECT_FALSE(Position::from(spec, flat)->is_open());
    EXPECT_FALSE(position->matches(flat));

    auto bigger = snapshot;
    bigger.quantity = qty(4);
    EXPECT_FALSE(position->matches(bigger));
    auto other_side = snapshot;
    other_side.side = PositionSide::Long;
    EXPECT_FALSE(position->matches(other_side));

    auto no_entry = snapshot;
    no_entry.entry_price.reset();
    EXPECT_FALSE(Position::from(spec, no_entry)) << "open, but at what price?";
    auto finer = snapshot;
    finer.quantity = Quantity<>(30, 1);
    EXPECT_FALSE(Position::from(spec, finer));
}

namespace {
    scoof::FundingPayment funding(const std::int64_t amount, const scoof::InstrumentId& instrument = BTCUSDT) {
        return {.instrument_id = instrument, .currency = USDT, .amount = usd(amount), .rate = scoof::Rate<>(1, 4), .mark_price = px(10000), .ts_event = 8h, .ts_init = 8h};
    }
}

TEST(Position, KeepsFundingApartFromProfitAndCommissions) {
    Position position(BTCUSDT, 2, 0);
    EXPECT_EQ(position.funding().raw(), 0);
    ASSERT_TRUE(position.apply(buy(2, 10000)));

    ASSERT_TRUE(position.apply(funding(-2)));
    ASSERT_TRUE(position.apply(funding(5)));
    EXPECT_EQ(position.funding(), usd(3));
    EXPECT_EQ(position.realized_pnl(), usd(0));
    EXPECT_EQ(position.quantity(), qty(2));
    EXPECT_EQ(position.fill_count(), 1u);
}

TEST(Position, RefusesFundingOfAnotherInstrument) {
    Position position(BTCUSDT, 2, 0);
    const auto other = *scoof::InstrumentId::from("ETHUSDT-LINEAR.BYBIT");
    EXPECT_EQ(position.apply(funding(-2, other)).error(), PositionError::WrongInstrument);
    EXPECT_EQ(position.funding().raw(), 0);
}

TEST(PositionNames, NameEachValue) {
    EXPECT_EQ(to_string(scoof::PositionSide::Flat), "flat");
    EXPECT_EQ(to_string(scoof::PositionSide::Long), "long");
    EXPECT_EQ(to_string(scoof::PositionSide::Short), "short");
    EXPECT_EQ(std::format("{:>6}", scoof::PositionSide::Long), "  long");
    EXPECT_EQ(to_string(scoof::PositionError::WrongInstrument), "wrong instrument");
    EXPECT_EQ(to_string(scoof::PositionError::Overflow), "overflow");
}
