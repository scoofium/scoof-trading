// Tests for Price, Quantity and Money, and for the types built on them.

#include <gtest/gtest.h>

#include <chrono>
#include <compare>
#include <cstdint>
#include <limits>
#include <optional>
#include <type_traits>

#include "QuoteTick.h"
#include "bar/Bar.h"
#include "domain/Money.h"
#include "domain/Price.h"
#include "domain/Quantity.h"
#include "instrument/Instruments.h"

namespace {
    using scoof::DYNAMIC_PRECISION;
    using scoof::Money;
    using scoof::Price;
    using scoof::Quantity;
    using namespace std::chrono_literals;

    constexpr std::int64_t MAX_SIGNED = std::numeric_limits<std::int64_t>::max();
    constexpr std::int64_t MIN_SIGNED = std::numeric_limits<std::int64_t>::min();
    constexpr std::uint64_t MAX_UNSIGNED = std::numeric_limits<std::uint64_t>::max();

    template<std::uint8_t P>
    constexpr Price<P> price(const std::int64_t raw) {
        return Price<P>(raw, P);
    }

    template<std::uint8_t P>
    constexpr Quantity<P> quantity(const std::uint64_t raw) {
        return Quantity<P>(raw, P);
    }

    template<std::uint8_t P>
    constexpr Money<P> money(const std::int64_t raw) {
        return Money<P>(raw, P);
    }
}

// Static precisions take no space; dynamic ones a byte, padded, as for Fixed.
static_assert(sizeof(Price<2>) == 8);
static_assert(sizeof(Quantity<8>) == 8);
static_assert(sizeof(Money<2>) == 8);
static_assert(sizeof(Price<>) == sizeof(scoof::Fixed<>));
static_assert(std::is_trivially_copyable_v<Price<>> && std::is_trivially_copyable_v<Quantity<>>);

// Usable in constant expressions.
static_assert(price<2>(150) + price<2>(-200) == price<2>(-50));
static_assert(price<2>(6500000) * quantity<8>(150000) == money<10>(975000000000));
static_assert(Price<2>::from(-1.25)->raw() == -125);
static_assert(Price<>::from("-1.25", 2)->raw() == -125);

// The kinds never mix: the only bridge is Price * Quantity = Money.
template<typename A, typename B>
concept Addable = requires(A a, B b) { a + b; };
template<typename A, typename B>
concept Multipliable = requires(A a, B b) { a * b; };
template<typename A, typename B>
concept Orderable = requires(A a, B b) { a < b; };

static_assert(Addable<Price<2>, Price<2>>);
static_assert(!Addable<Price<2>, Money<2>>);
static_assert(!Addable<Price<2>, Quantity<2>>);
static_assert(!Addable<Quantity<2>, scoof::Fixed<2>>);
static_assert(!Addable<Price<2>, Price<4>>);
static_assert(!Addable<Price<2>, Price<>>);
static_assert(!Orderable<Price<2>, Money<2>>);
static_assert(Multipliable<Price<2>, Quantity<8>>);
static_assert(Multipliable<Quantity<8>, Price<2>>);
static_assert(Multipliable<Price<>, Quantity<>>);
static_assert(!Multipliable<Price<2>, Price<2>>);
static_assert(!Multipliable<Quantity<2>, Quantity<2>>);
static_assert(!Multipliable<Price<2>, Money<2>>);
static_assert(!Multipliable<Price<2>, Quantity<>>);
static_assert(std::is_same_v<decltype(price<2>(1) * quantity<8>(1)), Money<10>>);
static_assert(std::is_same_v<decltype(Price<>(1, 2) * Quantity<>(1, 8)), Money<>>);
// Negation is for signed kinds only.
template<typename T>
concept Negatable = requires(T t) { -t; };
static_assert(Negatable<Price<2>> && Negatable<Money<2>> && !Negatable<Quantity<2>>);

TEST(Price, AddsSubtractsAndNegatesBelowZero) {
    EXPECT_EQ(price<2>(10000) - price<2>(10050), price<2>(-50));
    EXPECT_EQ(price<2>(-50) + price<2>(30), price<2>(-20));
    EXPECT_EQ(-price<2>(125), price<2>(-125));
    EXPECT_EQ(-price<2>(-125), price<2>(125));
    auto p = price<2>(100);
    p += price<2>(5);
    p -= price<2>(205);
    EXPECT_EQ(p, price<2>(-100));
}

TEST(Price, OrdersBySignedValue) {
    EXPECT_LT(price<2>(-1), price<2>(0));
    EXPECT_LT(price<2>(MIN_SIGNED), price<2>(MAX_SIGNED));
    EXPECT_EQ(price<2>(-5) <=> price<2>(-5), std::strong_ordering::equal);
}

TEST(Price, ScalesByACount) {
    // Five ticks of 0.01 below.
    EXPECT_EQ(price<2>(1) * -5, price<2>(-5));
    EXPECT_EQ(3 * price<2>(-7), price<2>(-21));
}

TEST(Price, DividesRoundingHalfAwayFromZero) {
    EXPECT_EQ((price<2>(100) + price<2>(103)) / 2, price<2>(102));
    EXPECT_EQ((price<2>(-100) + price<2>(-103)) / 2, price<2>(-102));
    EXPECT_EQ(price<2>(100) / -3, price<2>(-33));
    EXPECT_EQ(price<2>(-200) / 3, price<2>(-67));
    EXPECT_EQ(price<2>(-200) / -3, price<2>(67));
    EXPECT_EQ(price<0>(MIN_SIGNED) / 2, price<0>(MIN_SIGNED / 2));
    EXPECT_EQ(price<0>(MAX_SIGNED) / -1, price<0>(-MAX_SIGNED));
}

TEST(Price, FromFloatingPointKeepsTheSign) {
    EXPECT_EQ(Price<2>::from(123.45)->raw(), 12345);
    EXPECT_EQ(Price<2>::from(-123.45)->raw(), -12345);
    EXPECT_EQ(Price<0>::from(-0.5)->raw(), -1); // half away from zero
    EXPECT_EQ(Price<2>::from(-0.0)->raw(), 0);
    EXPECT_FALSE(Price<2>::from(std::numeric_limits<double>::quiet_NaN()).has_value());
    EXPECT_FALSE(Price<2>::from(-std::numeric_limits<double>::infinity()).has_value());
    // Fits a Fixed, but not the signed range.
    EXPECT_FALSE(Price<0>::from(1e19).has_value());
    EXPECT_FALSE(Price<0>::from(-1e19).has_value());
}

TEST(Price, FromStringAcceptsALeadingMinus) {
    EXPECT_EQ(Price<>::from("123.45", 2), Price<>(12345, 2));
    EXPECT_EQ(Price<>::from("-123.45", 2), Price<>(-12345, 2));
    EXPECT_EQ(Price<>::from("-0.005", 2), Price<>(-1, 2)); // half away from zero
    EXPECT_EQ(Price<>::from("-0", 2), Price<>(0, 2));
    EXPECT_EQ(Price<>::from("9223372036854775807", 0), Price<>(MAX_SIGNED, 0));
    EXPECT_EQ(Price<>::from("-9223372036854775807", 0), Price<>(-MAX_SIGNED, 0));
}

TEST(Price, FromStringRejectsMalformedAndOutOfRange) {
    EXPECT_FALSE(Price<>::from("-", 2).has_value());
    EXPECT_FALSE(Price<>::from("--1", 2).has_value());
    EXPECT_FALSE(Price<>::from("+1", 2).has_value());
    EXPECT_FALSE(Price<>::from("1-", 2).has_value());
    EXPECT_FALSE(Price<>::from("- 1", 2).has_value());
    // The range is symmetric, so the minimum itself is out.
    EXPECT_FALSE(Price<>::from("9223372036854775808", 0).has_value());
    EXPECT_FALSE(Price<>::from("-9223372036854775808", 0).has_value());
    EXPECT_FALSE(Price<>::from("1", DYNAMIC_PRECISION).has_value());
}

TEST(Price, CheckedOperationsReportOverflow) {
    EXPECT_EQ(scoof::checked_add(price<0>(MAX_SIGNED - 1), price<0>(1)), price<0>(MAX_SIGNED));
    EXPECT_FALSE(scoof::checked_add(price<0>(MAX_SIGNED), price<0>(1)).has_value());
    EXPECT_FALSE(scoof::checked_add(price<0>(MIN_SIGNED), price<0>(-1)).has_value());
    EXPECT_EQ(scoof::checked_sub(price<0>(0), price<0>(5)), price<0>(-5));
    EXPECT_FALSE(scoof::checked_sub(price<0>(MIN_SIGNED), price<0>(1)).has_value());
    EXPECT_FALSE(scoof::checked_sub(price<0>(0), price<0>(MIN_SIGNED)).has_value());
    EXPECT_EQ(scoof::checked_mul(price<0>(-4), 3), price<0>(-12));
    EXPECT_FALSE(scoof::checked_mul(price<0>(MAX_SIGNED), 2).has_value());
    EXPECT_FALSE(scoof::checked_mul(price<0>(MIN_SIGNED), -1).has_value());
    EXPECT_FALSE(scoof::checked_add(Price<>(1, 2), Price<>(1, 3)).has_value());
}

TEST(Price, Rescales) {
    EXPECT_EQ(scoof::rescale<4>(price<2>(-12345)), price<4>(-1234500));
    EXPECT_EQ(scoof::rescale<2>(price<4>(-1234550)), price<2>(-12346)); // half away from zero
    EXPECT_EQ(scoof::rescale<2>(price<4>(-1234549)), price<2>(-12345));
    EXPECT_FALSE(scoof::rescale<1>(price<0>(MAX_SIGNED)).has_value());
    EXPECT_FALSE(scoof::rescale<1>(price<0>(-MAX_SIGNED)).has_value());
    EXPECT_EQ(scoof::rescale(Price<>(-15, 1), 3), Price<>(-1500, 3));
    EXPECT_FALSE(scoof::rescale(Price<>(1, 1), DYNAMIC_PRECISION).has_value());
}

TEST(Quantity, FollowsFixed) {
    EXPECT_EQ(quantity<8>(150) + quantity<8>(50), quantity<8>(200));
    EXPECT_EQ(quantity<8>(150) - quantity<8>(50), quantity<8>(100));
    EXPECT_EQ(quantity<8>(1000) * 3u, quantity<8>(3000));
    EXPECT_EQ(3u * quantity<8>(1000), quantity<8>(3000));
    EXPECT_EQ(quantity<0>(5) / 2, quantity<0>(3));
    EXPECT_LT(quantity<8>(1), quantity<8>(2));
    auto q = quantity<8>(10);
    q += quantity<8>(5);
    q -= quantity<8>(3);
    EXPECT_EQ(q, quantity<8>(12));
    EXPECT_EQ(q.value(), scoof::Fixed<8>(12, 8));
}

TEST(Quantity, CheckedOperationsAndRescale) {
    EXPECT_FALSE(scoof::checked_sub(quantity<8>(1), quantity<8>(2)).has_value());
    EXPECT_FALSE(scoof::checked_add(quantity<0>(MAX_UNSIGNED), quantity<0>(1)).has_value());
    EXPECT_FALSE(scoof::checked_mul(quantity<0>(MAX_UNSIGNED), 2u).has_value());
    EXPECT_EQ(scoof::checked_mul(quantity<8>(5), 2u), quantity<8>(10));
    EXPECT_EQ(scoof::rescale<4>(quantity<8>(123456789)), quantity<4>(12346));
    EXPECT_EQ(scoof::rescale(Quantity<>(15, 1), 3), Quantity<>(1500, 3));
}

TEST(Quantity, ParsesLikeFixed) {
    EXPECT_EQ(Quantity<8>::from(0.0015)->raw(), 150000u);
    EXPECT_FALSE(Quantity<8>::from(-1.0).has_value());
    EXPECT_EQ(Quantity<>::from("0.0015", 8), Quantity<>(150000, 8));
    EXPECT_FALSE(Quantity<>::from("-1", 8).has_value());
}

TEST(Money, PriceTimesQuantityIsExact) {
    // 65000.00 * 0.00150000 = 97.5000000000
    const auto notional = price<2>(6500000) * quantity<8>(150000);
    EXPECT_EQ(notional, money<10>(975000000000));
    EXPECT_EQ(quantity<8>(150000) * price<2>(6500000), notional);
    // A negative price makes negative money.
    EXPECT_EQ(price<2>(-150) * quantity<0>(3), money<2>(-450));
    // Back at the currency's precision.
    EXPECT_EQ(scoof::rescale<2>(notional), money<2>(9750));
}

TEST(Money, DynamicPrecisionsAdd) {
    const auto notional = Price<>(6500000, 2) * Quantity<>(150000, 8);
    EXPECT_EQ(notional, Money<>(975000000000, 10));
    EXPECT_EQ(scoof::rescale(notional, 2), Money<>(9750, 2));
}

TEST(Money, CheckedNotionalReportsOverflow) {
    EXPECT_EQ(scoof::checked_mul(price<2>(-150), quantity<0>(3)), money<2>(-450));
    // Fits a std::uint64_t, but not a std::int64_t.
    EXPECT_FALSE(scoof::checked_mul(price<0>(1), quantity<0>(static_cast<std::uint64_t>(MAX_SIGNED) + 1)).has_value());
    EXPECT_FALSE(scoof::checked_mul(price<0>(MAX_SIGNED), quantity<0>(2)).has_value());
    EXPECT_FALSE(scoof::checked_mul(Price<>(1, 200), Quantity<>(1, 55)).has_value());
}

TEST(Money, AddsAndSubtracts) {
    auto pnl = money<2>(0);
    pnl += money<2>(9750);
    pnl -= money<2>(10000);
    EXPECT_EQ(pnl, money<2>(-250));
    EXPECT_EQ(pnl / 2, money<2>(-125));
}

TEST(DomainTypes, QuoteTickAndBarHandOutPricesAndQuantities) {
    const scoof::QuoteTick tick(2, 8, 6500000, 6500010, 150000, 250000, 1ms, 2ms);
    EXPECT_EQ(tick.ask() - tick.bid(), Price<>(10, 2));
    EXPECT_EQ(tick.bid_size() + tick.ask_size(), Quantity<>(400000, 8));
    EXPECT_EQ(tick.bid() * tick.bid_size(), Money<>(975000000000, 10));

    const scoof::Bar bar(2, 100, 105, -20, 110, 1ms, 2ms);
    EXPECT_EQ(bar.close() - bar.open(), Price<>(5, 2));
    EXPECT_LT(bar.low(), Price<>(0, 2));
    EXPECT_EQ(bar.high(), Price<>(110, 2));
}

TEST(DomainTypes, InstrumentsHoldCryptoFutures) {
    scoof::Instruments instruments;
    const auto btc = scoof::Currency::from(8, "BTC");
    const auto usdt = scoof::Currency::from(2, "USDT");
    ASSERT_TRUE(btc && usdt);
    const scoof::CryptoFuture* future = instruments.crypto_future(*btc, *usdt, std::uint8_t{2}, Quantity<>(1000, 8));
    ASSERT_NE(future, nullptr);
    EXPECT_EQ(future->size_increment() * 3u, Quantity<>(3000, 8));
    EXPECT_EQ(future->price_precision(), 2);
}

#ifndef NDEBUG
TEST(DomainTypesDeathTest, UncheckedOperatorsAssertTheirPreconditions) {
    EXPECT_DEATH((void)(price<0>(MAX_SIGNED) + price<0>(1)), "overflowed");
    EXPECT_DEATH((void)(-price<0>(MIN_SIGNED)), "negation overflowed");
    EXPECT_DEATH((void)(price<0>(MIN_SIGNED) / -1), "division overflowed");
    EXPECT_DEATH((void)(price<0>(1) / 0), "division by zero");
    EXPECT_DEATH((void)(price<0>(MAX_SIGNED) * quantity<0>(2)), "overflowed");
    EXPECT_DEATH((void)(Price<>(1, 2) + Price<>(1, 3)), "different precisions");
    EXPECT_DEATH((void)(quantity<0>(1) - quantity<0>(2)), "below zero");
}
#endif
