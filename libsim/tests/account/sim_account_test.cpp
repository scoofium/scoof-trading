// Tests for SimAccount: what deposits, fills and funding do to a simulated venue's balances and
// positions, what the account is worth, and its largest fall.

#include <gtest/gtest.h>

#include <chrono>
#include <cstdint>
#include <format>
#include <optional>

#include "model/domain/Identifier.h"
#include "model/domain/Money.h"
#include "model/domain/Price.h"
#include "model/domain/Quantity.h"
#include "model/domain/Rate.h"
#include "model/funding/FundingPayment.h"
#include "model/order/OrderSide.h"
#include "model/order/event/OrderFilled.h"
#include "model/position/Position.h"
#include "sim/account/SimAccount.h"
#include "support/sim_test_support.h"

namespace {
    using scoof::Currency;
    using scoof::Instrument;
    using scoof::Money;
    using scoof::OrderFilled;
    using scoof::OrderSide;
    using scoof::Position;
    using scoof::Price;
    using scoof::Quantity;
    using scoof::sim::SimAccount;
    using scoof::sim::test::btc_coin;
    using scoof::sim::test::usdt;
    using namespace std::chrono_literals;

    // Hundredths of a millionth: the precision of the test's currencies.
    Money coins(const std::int64_t raw) {
        return Money(raw, 8);
    }

    // `size` raw units of `instrument` at `price` tenths, charged `commission` hundred-millionths
    // of `charged_in`, at `at`.
    OrderFilled fill(const Instrument& instrument, const OrderSide side, const Quantity size, const std::int64_t price, const std::int64_t commission,
                     const Currency& charged_in, const std::chrono::milliseconds at = 0ms) {
        static int next = 0;
        ++next;
        return OrderFilled{.client_order_id = *scoof::ClientOrderId::from(std::format("o{}", next)),
                           .venue_order_id = *scoof::VenueOrderId::from(std::format("v{}", next)),
                           .instrument_id = scoof::spec_of(instrument).id(),
                           .trade_id = *scoof::TradeId::from(std::format("t{}", next)),
                           .side = side,
                           .last_quantity = size,
                           .last_price = Price(price, 1),
                           .commission = coins(commission),
                           .commission_currency = charged_in,
                           .ts_venue = at,
                           .ts_local = at};
    }

    const Instrument& perpetual() {
        static const Instrument instrument = *scoof::sim::test::instruments().find(scoof::sim::test::btc());
        return instrument;
    }

    const Instrument& pair() {
        static const Instrument instrument = scoof::sim::test::spot_pair();
        return instrument;
    }

    // Each mark at `price` tenths.
    SimAccount::Marks marked_at(const std::int64_t price) {
        return [price](const Position&) { return std::optional(Price(price, 1)); };
    }
}

TEST(SimAccountTest, DepositsAddUpAtTheirCurrencysPrecision) {
    SimAccount account;
    EXPECT_EQ(account.balance("USDT"), std::nullopt);
    ASSERT_TRUE(account.deposit(usdt(), Money(1000, 0), 1s));
    ASSERT_TRUE(account.deposit(usdt(), Money(5, 1), 2s));
    EXPECT_EQ(account.balance("USDT"), coins(100050000000));
    ASSERT_NE(account.currency("USDT"), nullptr);
    EXPECT_EQ(*account.currency("USDT"), usdt());
    ASSERT_EQ(account.history().size(), 2u);
    EXPECT_EQ(account.history()[1].ts, 2s);
    EXPECT_EQ(account.history()[1].balance, coins(100050000000));

    // 10^11 is past what hundred-millionths count: refused, changing nothing.
    EXPECT_FALSE(account.deposit(usdt(), Money(100000000000, 0)));
    EXPECT_EQ(account.balance("USDT"), coins(100050000000));
    EXPECT_EQ(account.history().size(), 2u);
}

TEST(SimAccountTest, AContractsFillMovesItsProfitAndItsCommission) {
    SimAccount account;
    ASSERT_TRUE(account.deposit(usdt(), Money(1000, 0)));
    // Long 1 at 65000.0, charged 6.5; out at 65100.0, charged 6.51.
    ASSERT_TRUE(account.apply(perpetual(), usdt(), fill(perpetual(), OrderSide::Buy, Quantity(1000, 3), 650000, 650000000, usdt(), 1s)));
    EXPECT_EQ(account.balance("USDT"), coins(99350000000));
    ASSERT_NE(account.position(scoof::sim::test::btc()), nullptr);
    EXPECT_TRUE(account.position(scoof::sim::test::btc())->is_open());

    // What it would make closed at the mark counts in its worth; with no mark it has none.
    EXPECT_EQ(account.equity("USDT", marked_at(640000)), coins(-650000000)); // 993.5 less 1000 open
    EXPECT_EQ(account.equity("USDT", [](const Position&) { return std::optional<Price>(); }), std::nullopt);
    EXPECT_EQ(account.equity("EUR", marked_at(640000)), std::nullopt);

    ASSERT_TRUE(account.apply(perpetual(), usdt(), fill(perpetual(), OrderSide::Sell, Quantity(1000, 3), 651000, 651000000, usdt(), 2s)));
    EXPECT_EQ(account.balance("USDT"), coins(108699000000)); // 993.5 + 100 - 6.51
    EXPECT_FALSE(account.position(scoof::sim::test::btc())->is_open());
    EXPECT_EQ(account.equity("USDT", marked_at(1)), account.balance("USDT"));
    // The first commission is the largest fall: the profit and the second came together.
    EXPECT_EQ(account.max_drawdown("USDT"), coins(650000000));
    EXPECT_EQ(account.max_drawdown("EUR"), std::nullopt);
}

TEST(SimAccountTest, AContractsBalanceMayGoBelowZero) {
    SimAccount account;
    // No margin is kept: the commission of a fill with nothing deposited is owed.
    ASSERT_TRUE(account.apply(perpetual(), usdt(), fill(perpetual(), OrderSide::Buy, Quantity(1000, 3), 650000, 650000000, usdt())));
    EXPECT_EQ(account.balance("USDT"), coins(-650000000));
}

TEST(SimAccountTest, APairsFillIsCashThatNeitherBalanceMayGoBelowZeroFor) {
    SimAccount account;
    ASSERT_TRUE(account.deposit(usdt(), Money(10000, 0)));
    // 0.1 BTC at 65000.0 for 6500, charged 0.0001 BTC of what it bought.
    ASSERT_TRUE(account.apply(pair(), usdt(), fill(pair(), OrderSide::Buy, Quantity(100000, 6), 650000, 10000, btc_coin(), 1s)));
    EXPECT_EQ(account.balance("USDT"), coins(350000000000));
    EXPECT_EQ(account.balance("BTC"), coins(9990000));
    EXPECT_EQ(account.position(scoof::sim::test::btc_spot())->quantity(), Quantity(99900, 6));

    // Another 0.1 is 6500 of the 3500 left; a sale of 0.2, more than the 0.0999 held.
    EXPECT_FALSE(account.apply(pair(), usdt(), fill(pair(), OrderSide::Buy, Quantity(100000, 6), 650000, 10000, btc_coin(), 2s)));
    EXPECT_FALSE(account.apply(pair(), usdt(), fill(pair(), OrderSide::Sell, Quantity(200000, 6), 650000, 0, usdt(), 2s)));
    EXPECT_EQ(account.balance("USDT"), coins(350000000000));
    EXPECT_EQ(account.balance("BTC"), coins(9990000));
    EXPECT_EQ(account.position(scoof::sim::test::btc_spot())->quantity(), Quantity(99900, 6));

    // Worth the coins at the mark in dollars, and nothing more in bitcoin, which holds no more
    // than the position.
    EXPECT_EQ(account.equity("USDT", marked_at(660000)), coins(1009340000000)); // 3500 + 0.0999 at 66000.0
    EXPECT_EQ(account.equity("BTC", marked_at(660000)), coins(0));
    // Buying is no fall; the fee, 0.0001 BTC at its cost, is.
    EXPECT_EQ(account.max_drawdown("USDT"), coins(650000000));
}

TEST(SimAccountTest, FundingGoesToTheBalanceAndIsKeptApart) {
    SimAccount account;
    ASSERT_TRUE(account.deposit(usdt(), Money(1000, 0)));
    const scoof::FundingPayment paid{.instrument_id = scoof::sim::test::btc(),
                                     .currency = usdt(),
                                     .amount = coins(-65000000),
                                     .rate = scoof::Rate(1, 4),
                                     .mark_price = Price(650000, 1),
                                     .ts_venue = 3s,
                                     .ts_local = 3s};
    // Of a position no fill moved: refused.
    EXPECT_FALSE(account.apply(paid));
    EXPECT_TRUE(account.funding().empty());

    ASSERT_TRUE(account.apply(perpetual(), usdt(), fill(perpetual(), OrderSide::Buy, Quantity(100, 3), 650000, 0, usdt(), 1s)));
    ASSERT_TRUE(account.apply(paid));
    ASSERT_TRUE(account.apply(paid));
    EXPECT_EQ(account.balance("USDT"), coins(99870000000));
    EXPECT_EQ(account.funding().at("USDT"), coins(-130000000));
    EXPECT_EQ(account.position(scoof::sim::test::btc())->funding(), coins(-130000000));
}

TEST(SimAccountTest, ClearForgetsEverything) {
    SimAccount account;
    ASSERT_TRUE(account.deposit(usdt(), Money(1000, 0)));
    ASSERT_TRUE(account.apply(perpetual(), usdt(), fill(perpetual(), OrderSide::Buy, Quantity(100, 3), 650000, 0, usdt())));
    account.clear();
    EXPECT_TRUE(account.balances().empty());
    EXPECT_TRUE(account.history().empty());
    EXPECT_EQ(account.position(scoof::sim::test::btc()), nullptr);
    EXPECT_EQ(account.currency("USDT"), nullptr);
}
