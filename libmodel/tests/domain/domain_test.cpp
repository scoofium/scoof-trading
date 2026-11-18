// Tests for Price, Quantity and Money, and for the types built on them. They are Fixed types,
// whose arithmetic libtools tests; these test what the domain adds: which kinds mix, and how.

#include <gtest/gtest.h>

#include <chrono>
#include <compare>
#include <cstdint>
#include <limits>
#include <optional>
#include <type_traits>

#include "model/bar/Bar.h"
#include "model/domain/Money.h"
#include "model/domain/Price.h"
#include "model/domain/Quantity.h"
#include "model/tick/QuoteTick.h"

namespace {
    using scoof::DYNAMIC_PRECISION;
    using scoof::Money;
    using scoof::Price;
    using scoof::Quantity;
    using namespace std::chrono_literals;

    constexpr std::int64_t MAX_SIGNED = std::numeric_limits<std::int64_t>::max();
    constexpr std::int64_t MIN_SIGNED = std::numeric_limits<std::int64_t>::min();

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
// Each kind is a distinct type, even where the representation is the same.
static_assert(!std::is_same_v<Price<2>, Money<2>>);
static_assert(!std::is_same_v<Price<2>, scoof::SignedFixed<2>>);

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
static_assert(!Multipliable<Price<2>, scoof::Fixed<8>>);
static_assert(!Multipliable<Money<2>, Quantity<8>>);
static_assert(std::is_same_v<decltype(price<2>(1) * quantity<8>(1)), Money<10>>);
static_assert(std::is_same_v<decltype(Price<>(1, 2) * Quantity<>(1, 8)), Money<>>);
// Negation is for signed kinds only.
template<typename T>
concept Negatable = requires(T t) { -t; };
static_assert(Negatable<Price<2>> && Negatable<Money<2>> && !Negatable<Quantity<2>>);


TEST(Quantity, IsAnUnsignedFixed) {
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
    EXPECT_EQ(Quantity<>::from("0.0015", 8), Quantity<>(150000, 8));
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
    // Exactly the signed minimum fits.
    EXPECT_EQ(scoof::checked_mul(price<0>(-1), quantity<0>(static_cast<std::uint64_t>(MAX_SIGNED) + 1)), money<0>(MIN_SIGNED));
    EXPECT_EQ(price<0>(-1) * quantity<0>(static_cast<std::uint64_t>(MAX_SIGNED) + 1), money<0>(MIN_SIGNED));
    EXPECT_FALSE(scoof::checked_mul(Price<>(1, 200), Quantity<>(1, 55)).has_value());
}

TEST(Money, AddsAndSubtracts) {
    auto pnl = money<2>(0);
    pnl += money<2>(9750);
    pnl -= money<2>(10000);
    EXPECT_EQ(pnl, money<2>(-250));
    EXPECT_EQ(pnl / 2, money<2>(-125));
}

TEST(Money, CheckedAddAddsAtTheFinerPrecision) {
    EXPECT_TRUE(scoof::identical(*scoof::checked_add(Money<>(150, 2), Money<>(-25, 3)), Money<>(1475, 3)));
    EXPECT_TRUE(scoof::identical(*scoof::checked_add(Money<>(-1, 8), Money<>(1, 0)), Money<>(99999999, 8)));
    // Rescaled finer, the coarser one no longer fits; and the sum may not either.
    EXPECT_FALSE(scoof::checked_add(Money<>(MAX_SIGNED / 10 + 1, 0), Money<>(1, 1)));
    EXPECT_FALSE(scoof::checked_add(Money<>(MAX_SIGNED, 2), Money<>(1, 2)));
}

TEST(Money, AsMoneyIsTheAmountOfACoin) {
    EXPECT_TRUE(scoof::identical(*scoof::as_money(Quantity<>(99900, 6)), Money<>(99900, 6)));
    // A quantity past the signed maximum is no amount of money, where a cast of its raw went below zero.
    EXPECT_FALSE(scoof::as_money(Quantity<>(static_cast<std::uint64_t>(MAX_SIGNED) + 1, 8)));
}

TEST(Money, AveragePriceIsRoundedOnce) {
    // 0.749 over 3 is 0.24966...: 0.2 at one digit. Rounded first at the 3 digits of the
    // notional, it was 0.250, and then 0.3.
    EXPECT_TRUE(scoof::identical(*scoof::average_price(Money<>(749, 3), Quantity<>(3, 0), 1), Price<>(2, 1)));
    // A notional coarser than the quantity is no matter: 1 over 0.00000003.
    EXPECT_TRUE(scoof::identical(*scoof::average_price(Money<>(1, 0), Quantity<>(3, 8), 2), Price<>(3333333333, 2)));
    EXPECT_FALSE(scoof::average_price(Money<>(1, 0), Quantity<>(0, 8), 2));
}

TEST(Money, NotionalAtIsRoundedOnceAndNeverOverflowsOnTheWay) {
    // 65000.5 times 0.100, at the cents of USDT.
    EXPECT_TRUE(scoof::identical(*scoof::notional_at(Price<>(650005, 1), Quantity<>(100, 3), 2), Money<>(650005, 2)));
    // 92233720368547758.07 times 0.00000010 is beyond the raw at precision 10, not at 2.
    EXPECT_FALSE(scoof::checked_mul(Price<>(MAX_SIGNED, 2), Quantity<>(10, 8)));
    EXPECT_TRUE(scoof::identical(*scoof::notional_at(Price<>(MAX_SIGNED, 2), Quantity<>(10, 8), 2), Money<>(922337203685, 2)));
}

TEST(Price, WithinBpsBoundsTheDeviationExactly) {
    const Price<> reference(10000, 2); // 100.00
    // 50 bps of 100.00 is 0.50, either way, at any precision.
    EXPECT_TRUE(scoof::within_bps(Price<>(10050, 2), reference, 50));
    EXPECT_TRUE(scoof::within_bps(Price<>(9950, 2), reference, 50));
    EXPECT_TRUE(scoof::within_bps(Price<>(100500, 3), reference, 50));
    EXPECT_FALSE(scoof::within_bps(Price<>(100501, 3), reference, 50));
    EXPECT_FALSE(scoof::within_bps(Price<>(9949, 2), reference, 50));
    // Of a negative reference, by its magnitude.
    EXPECT_TRUE(scoof::within_bps(Price<>(-10050, 2), Price<>(-10000, 2), 50));
    EXPECT_FALSE(scoof::within_bps(Price<>(1, 2), Price<>(0, 2), 50));
    // Out of range is never within.
    EXPECT_FALSE(scoof::within_bps(Price<>(MAX_SIGNED, 0), Price<>(MIN_SIGNED, 0), 10'000));
}

TEST(DomainTypes, QuoteTickMidIsExactOneDigitFiner) {
    const auto btcusdt = *scoof::InstrumentId::from("BTCUSDT.BINANCE");
    EXPECT_EQ(scoof::QuoteTick::from(btcusdt, Price<>(100, 2), Price<>(101, 2), Quantity<>(1, 0), Quantity<>(1, 0), 1ms, 1ms).value().mid_price(), Price<>(1005, 3));
    EXPECT_EQ(scoof::QuoteTick::from(btcusdt, Price<>(-100, 2), Price<>(100, 2), Quantity<>(1, 0), Quantity<>(1, 0), 1ms, 1ms).value().mid_price(), Price<>(0, 3));
    EXPECT_FALSE(scoof::QuoteTick::from(btcusdt, Price<>(MAX_SIGNED, 2), Price<>(MAX_SIGNED, 2), Quantity<>(1, 0), Quantity<>(1, 0), 1ms, 1ms).value().mid_price());
    EXPECT_FALSE(scoof::QuoteTick::from(btcusdt, Price<>(1, DYNAMIC_PRECISION - 1), Price<>(1, DYNAMIC_PRECISION - 1), Quantity<>(1, 0), Quantity<>(1, 0), 1ms, 1ms).value().mid_price());
}

TEST(DomainTypes, AQuoteTickIsMadeOnlyOfOnePrecisionASideAndNeverCrossed) {
    const auto btcusdt = *scoof::InstrumentId::from("BTCUSDT-LINEAR.BYBIT");
    const auto quote = [&](const Price<> bid, const Price<> ask, const Quantity<> bid_size, const Quantity<> ask_size) {
        return scoof::QuoteTick::from(btcusdt, bid, ask, bid_size, ask_size, 1ms, 2ms);
    };
    const auto made = quote(Price<>(10000, 2), Price<>(10001, 2), Quantity<>(5, 3), Quantity<>(7, 3));
    ASSERT_TRUE(made);
    EXPECT_EQ(made->bid(), Price<>(10000, 2));
    EXPECT_EQ(made->ask_size(), Quantity<>(7, 3));
    EXPECT_EQ(made->ts_venue(), scoof::VenueTime(1ms));
    EXPECT_EQ(made->ts_local(), scoof::LocalTime(2ms));

    EXPECT_TRUE(quote(Price<>(10000, 2), Price<>(10000, 2), Quantity<>(5, 3), Quantity<>(7, 3))) << "a bid at the ask";
    EXPECT_FALSE(quote(Price<>(10001, 2), Price<>(10000, 2), Quantity<>(5, 3), Quantity<>(7, 3))) << "crossed";
    EXPECT_FALSE(quote(Price<>(10000, 2), Price<>(100010, 3), Quantity<>(5, 3), Quantity<>(7, 3))) << "prices of two precisions";
    EXPECT_FALSE(quote(Price<>(10000, 2), Price<>(10001, 2), Quantity<>(5, 3), Quantity<>(70, 4))) << "sizes of two precisions";
}

TEST(DomainTypes, QuoteTickAndBarHandOutPricesAndQuantities) {
    const auto btcusdt = *scoof::InstrumentId::from("BTCUSDT.BINANCE");
    const auto tick = scoof::QuoteTick::from(btcusdt, Price<>(6500000, 2), Price<>(6500010, 2), Quantity<>(150000, 8), Quantity<>(250000, 8), 1ms, 2ms).value();
    EXPECT_EQ(tick.ask() - tick.bid(), Price<>(10, 2));
    EXPECT_EQ(tick.bid_size() + tick.ask_size(), Quantity<>(400000, 8));
    EXPECT_EQ(tick.bid() * tick.bid_size(), Money<>(975000000000, 10));

    const scoof::BarType bar_type(btcusdt, *scoof::BarSpecification::from("1-MINUTE-LAST"));
    const auto bar = *scoof::Bar::from(bar_type, Price<>(100, 2), Price<>(110, 2), Price<>(-20, 2), Price<>(105, 2), Quantity<>(7, 8), 1ms, 2ms);
    EXPECT_EQ(bar.close() - bar.open(), Price<>(5, 2));
    EXPECT_LT(bar.low(), Price<>(0, 2));
    EXPECT_EQ(bar.high(), Price<>(110, 2));
}

#ifndef NDEBUG
TEST(DomainTypesDeathTest, UncheckedOperatorsAssertTheirPreconditions) {
    EXPECT_DEATH((void)(price<0>(MAX_SIGNED) * quantity<0>(2)), "overflowed");
    EXPECT_DEATH((void)(price<0>(-1) * quantity<0>(static_cast<std::uint64_t>(MAX_SIGNED) + 2)), "overflowed");
    EXPECT_DEATH((void)(quantity<0>(1) - quantity<0>(2)), "below zero");
}
#endif
