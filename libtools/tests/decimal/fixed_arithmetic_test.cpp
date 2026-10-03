#include <gtest/gtest.h>

#include <compare>
#include <cstdint>
#include <limits>
#include <optional>
#include <type_traits>

#include "decimal/Fixed.h"

namespace {
    using scoof::Fixed;
    using scoof::DYNAMIC_PRECISION;

    constexpr std::uint64_t MAX_RAW = std::numeric_limits<std::uint64_t>::max();

    template<std::uint8_t P>
    constexpr Fixed<P> fixed(const std::uint64_t raw) {
        return Fixed<P>(raw, P);
    }

    constexpr Fixed<> dynamic(const std::uint64_t raw, const std::uint8_t precision) {
        return Fixed<>(raw, precision);
    }
}

// Everything is usable in constant expressions.
static_assert(fixed<2>(150) + fixed<2>(25) == fixed<2>(175));
static_assert(fixed<2>(150) - fixed<2>(25) == fixed<2>(125));
static_assert(fixed<2>(150) * fixed<4>(20000) == fixed<6>(3000000));
static_assert(fixed<2>(103) / 2 == fixed<2>(52));
static_assert(fixed<2>(100) < fixed<2>(101));
static_assert(scoof::rescale<4>(fixed<2>(150))->raw() == 15000);
static_assert(!scoof::checked_sub(fixed<2>(1), fixed<2>(2)).has_value());
static_assert(fixed<2>(150).precision() == 2);
static_assert(dynamic(150, 3).precision() == 3);

// The product's precision is the sum of the factors' precisions, and dynamic stays dynamic.
static_assert(std::is_same_v<decltype(fixed<2>(1) * fixed<8>(1)), Fixed<10>>);
static_assert(std::is_same_v<decltype(dynamic(1, 2) * dynamic(1, 8)), Fixed<>>);
static_assert(std::is_same_v<decltype(fixed<2>(1) * 3u), Fixed<2>>);

// Values of different static precisions, or static with dynamic, do not mix.
template<typename A, typename B>
concept Addable = requires(A a, B b) { a + b; };
template<typename A, typename B>
concept Subtractable = requires(A a, B b) { a - b; };
template<typename A, typename B>
concept Orderable = requires(A a, B b) { a < b; };
template<typename A, typename B>
concept Multipliable = requires(A a, B b) { a * b; };

static_assert(Addable<Fixed<2>, Fixed<2>>);
static_assert(!Addable<Fixed<2>, Fixed<4>>);
static_assert(!Addable<Fixed<2>, Fixed<>>);
static_assert(!Addable<Fixed<2>, std::uint64_t>);
static_assert(!Subtractable<Fixed<2>, Fixed<4>>);
static_assert(!Orderable<Fixed<2>, Fixed<4>>);
static_assert(Multipliable<Fixed<2>, Fixed<4>>);
static_assert(!Multipliable<Fixed<2>, Fixed<>>);
// The product's precision must still be a static one.
static_assert(!Multipliable<Fixed<200>, Fixed<100>>);

TEST(FixedArithmetic, AddsAndSubtractsAtTheSamePrecision) {
    EXPECT_EQ(fixed<2>(12345) + fixed<2>(55), fixed<2>(12400));
    EXPECT_EQ(fixed<8>(1) + fixed<8>(0), fixed<8>(1));
    EXPECT_EQ(fixed<2>(12345) - fixed<2>(45), fixed<2>(12300));
    EXPECT_EQ(fixed<2>(7) - fixed<2>(7), fixed<2>(0));
}

TEST(FixedArithmetic, CompoundAssignmentUpdatesInPlace) {
    auto total = fixed<4>(10000);
    total += fixed<4>(2500);
    EXPECT_EQ(total, fixed<4>(12500));
    total -= fixed<4>(500);
    EXPECT_EQ(total, fixed<4>(12000));
}

TEST(FixedArithmetic, ReachesTheEdgesOfTheRawRange) {
    EXPECT_EQ((fixed<0>(MAX_RAW - 1) + fixed<0>(1)).raw(), MAX_RAW);
    EXPECT_EQ((fixed<0>(MAX_RAW) - fixed<0>(MAX_RAW)).raw(), 0u);
}

TEST(FixedArithmetic, OrdersByValue) {
    EXPECT_LT(fixed<2>(100), fixed<2>(101));
    EXPECT_GT(fixed<2>(MAX_RAW), fixed<2>(0));
    EXPECT_LE(fixed<2>(5), fixed<2>(5));
    EXPECT_EQ(fixed<2>(5) <=> fixed<2>(5), std::strong_ordering::equal);
    EXPECT_NE(fixed<2>(5), fixed<2>(6));
}

TEST(FixedArithmetic, MultipliesExactlyAddingPrecisions) {
    // 123.45 * 0.5000 = 61.725000
    const auto notional = fixed<2>(12345) * fixed<4>(5000);
    EXPECT_EQ(notional.raw(), 61725000u);
    EXPECT_EQ(notional.precision(), 6);
    // Price at 2 times quantity at 8: 65000.00 * 0.00150000 = 97.5 at precision 10.
    EXPECT_EQ((fixed<2>(6500000) * fixed<8>(150000)).raw(), 975000000000u);
    EXPECT_EQ((fixed<2>(12345) * fixed<2>(0)).raw(), 0u);
}

TEST(FixedArithmetic, ScalesByACount) {
    EXPECT_EQ(fixed<8>(1000) * 3u, fixed<8>(3000));
    EXPECT_EQ(3u * fixed<8>(1000), fixed<8>(3000));
    EXPECT_EQ(fixed<8>(1000) * 0u, fixed<8>(0));
}

TEST(FixedArithmetic, DividesByACountRoundingHalfUp) {
    EXPECT_EQ(fixed<2>(300) / 3, fixed<2>(100));
    // The mid of 1.00 and 1.03 is 1.015, which rounds up to 1.02.
    EXPECT_EQ((fixed<2>(100) + fixed<2>(103)) / 2, fixed<2>(102));
    EXPECT_EQ(fixed<2>(100) / 3, fixed<2>(33));  // 33.33 rounds down
    EXPECT_EQ(fixed<2>(200) / 3, fixed<2>(67));  // 66.67 rounds up
    EXPECT_EQ(fixed<0>(1) / 2, fixed<0>(1));     // exactly half rounds up
    EXPECT_EQ(fixed<0>(MAX_RAW) / 1, fixed<0>(MAX_RAW));
    EXPECT_EQ(fixed<0>(MAX_RAW) / 2, fixed<0>(MAX_RAW / 2 + 1));
    EXPECT_EQ(fixed<0>(MAX_RAW) / MAX_RAW, fixed<0>(1));
    EXPECT_EQ(fixed<0>(MAX_RAW - 1) / MAX_RAW, fixed<0>(1));
}

TEST(FixedArithmetic, CheckedAddReportsOverflow) {
    EXPECT_EQ(scoof::checked_add(fixed<2>(1), fixed<2>(2)), fixed<2>(3));
    EXPECT_EQ(scoof::checked_add(fixed<2>(MAX_RAW - 1), fixed<2>(1)), fixed<2>(MAX_RAW));
    EXPECT_FALSE(scoof::checked_add(fixed<2>(MAX_RAW), fixed<2>(1)).has_value());
}

TEST(FixedArithmetic, CheckedSubReportsGoingBelowZero) {
    EXPECT_EQ(scoof::checked_sub(fixed<2>(5), fixed<2>(5)), fixed<2>(0));
    EXPECT_FALSE(scoof::checked_sub(fixed<2>(5), fixed<2>(6)).has_value());
    EXPECT_FALSE(scoof::checked_sub(fixed<2>(0), fixed<2>(MAX_RAW)).has_value());
}

TEST(FixedArithmetic, CheckedMulReportsOverflow) {
    EXPECT_EQ(scoof::checked_mul(fixed<2>(12345), fixed<4>(5000)), fixed<6>(61725000));
    EXPECT_EQ(scoof::checked_mul(fixed<0>(MAX_RAW), fixed<0>(1)), fixed<0>(MAX_RAW));
    EXPECT_EQ(scoof::checked_mul(fixed<0>(MAX_RAW), fixed<0>(0)), fixed<0>(0));
    EXPECT_FALSE(scoof::checked_mul(fixed<0>(MAX_RAW), fixed<0>(2)).has_value());
    EXPECT_FALSE(scoof::checked_mul(fixed<0>(1ull << 32), fixed<0>(1ull << 32)).has_value());

    EXPECT_EQ(scoof::checked_mul(fixed<8>(1000), 3u), fixed<8>(3000));
    EXPECT_FALSE(scoof::checked_mul(fixed<8>(MAX_RAW / 2 + 1), 2u).has_value());
}

TEST(FixedArithmetic, RescalesFinerExactly) {
    EXPECT_EQ(scoof::rescale<4>(fixed<2>(12345)), fixed<4>(1234500));
    EXPECT_EQ(scoof::rescale<2>(fixed<2>(12345)), fixed<2>(12345));
    EXPECT_EQ(scoof::rescale<19>(fixed<0>(1)), fixed<19>(10000000000000000000u));
    // Zero fits at any precision.
    EXPECT_EQ(scoof::rescale<100>(fixed<0>(0)), fixed<100>(0));
}

TEST(FixedArithmetic, RescaleFinerReportsOverflow) {
    EXPECT_FALSE(scoof::rescale<1>(fixed<0>(MAX_RAW)).has_value());
    EXPECT_FALSE(scoof::rescale<20>(fixed<0>(1)).has_value());
}

TEST(FixedArithmetic, RescalesCoarserRoundingHalfUp) {
    EXPECT_EQ(scoof::rescale<2>(fixed<4>(1234500)), fixed<2>(12345));
    EXPECT_EQ(scoof::rescale<2>(fixed<4>(1234549)), fixed<2>(12345));
    EXPECT_EQ(scoof::rescale<2>(fixed<4>(1234550)), fixed<2>(12346));
    EXPECT_EQ(scoof::rescale<0>(fixed<2>(99)), fixed<0>(1));
    EXPECT_EQ(scoof::rescale<0>(fixed<19>(MAX_RAW)), fixed<0>(2)); // 1.8446... rounds to 2
    // Anything is less than half of 10^20 raw units, so it rounds to zero.
    EXPECT_EQ(scoof::rescale<0>(fixed<20>(MAX_RAW)), fixed<0>(0));
}

TEST(FixedArithmetic, NotionalBackToPricePrecision) {
    // 65000.00 * 0.00150000 = 97.50 at the price's precision.
    const auto notional = scoof::rescale<2>(fixed<2>(6500000) * fixed<8>(150000));
    EXPECT_EQ(notional, fixed<2>(9750));
}

TEST(FixedArithmeticDynamic, AddsSubtractsAndOrdersAtTheSamePrecision) {
    EXPECT_EQ(dynamic(12345, 2) + dynamic(55, 2), dynamic(12400, 2));
    EXPECT_EQ(dynamic(12345, 2) - dynamic(45, 2), dynamic(12300, 2));
    EXPECT_LT(dynamic(100, 3), dynamic(101, 3));
    EXPECT_EQ((dynamic(100, 3) + dynamic(1, 3)).precision(), 3);
}

TEST(FixedArithmeticDynamic, EqualityIncludesThePrecision) {
    // 1.5 and 1.50 are equal in value, but not as Fixed values: equality never asserts.
    EXPECT_NE(dynamic(15, 1), dynamic(150, 2));
    EXPECT_EQ(dynamic(15, 1), dynamic(15, 1));
}

TEST(FixedArithmeticDynamic, MultipliesAddingPrecisions) {
    const auto notional = dynamic(12345, 2) * dynamic(5000, 4);
    EXPECT_EQ(notional, dynamic(61725000, 6));
    EXPECT_EQ(dynamic(103, 2) / 2, dynamic(52, 2));
    EXPECT_EQ(dynamic(1000, 8) * 3u, dynamic(3000, 8));
}

TEST(FixedArithmeticDynamic, CheckedOperationsRejectMixedPrecisions) {
    EXPECT_EQ(scoof::checked_add(dynamic(1, 2), dynamic(2, 2)), dynamic(3, 2));
    EXPECT_FALSE(scoof::checked_add(dynamic(1, 2), dynamic(2, 3)).has_value());
    EXPECT_FALSE(scoof::checked_sub(dynamic(5, 2), dynamic(1, 3)).has_value());
    EXPECT_FALSE(scoof::checked_add(dynamic(MAX_RAW, 2), dynamic(1, 2)).has_value());
}

TEST(FixedArithmeticDynamic, CheckedMulRejectsAnOutOfRangePrecision) {
    EXPECT_EQ(scoof::checked_mul(dynamic(2, 100), dynamic(3, 100)), dynamic(6, 200));
    EXPECT_FALSE(scoof::checked_mul(dynamic(2, 200), dynamic(3, 100)).has_value());
    // The sum may not be the DYNAMIC_PRECISION sentinel either.
    EXPECT_FALSE(scoof::checked_mul(dynamic(2, 200), dynamic(3, 55)).has_value());
}

TEST(FixedArithmeticDynamic, Rescales) {
    EXPECT_EQ(scoof::rescale(dynamic(12345, 2), 4), dynamic(1234500, 4));
    EXPECT_EQ(scoof::rescale(dynamic(1234550, 4), 2), dynamic(12346, 2));
    EXPECT_FALSE(scoof::rescale(dynamic(MAX_RAW, 0), 1).has_value());
    EXPECT_FALSE(scoof::rescale(dynamic(1, 2), DYNAMIC_PRECISION).has_value());
}

#ifndef NDEBUG
// The unchecked operators assert their preconditions in debug builds.
TEST(FixedArithmeticDeathTest, UncheckedOperatorsAssertTheirPreconditions) {
    EXPECT_DEATH((void)(fixed<0>(MAX_RAW) + fixed<0>(1)), "overflowed");
    EXPECT_DEATH((void)(fixed<0>(1) - fixed<0>(2)), "below zero");
    EXPECT_DEATH((void)(fixed<0>(MAX_RAW) * fixed<0>(2)), "overflowed");
    EXPECT_DEATH((void)(fixed<0>(1) / 0), "division by zero");
    EXPECT_DEATH((void)(dynamic(1, 2) + dynamic(1, 3)), "different precisions");
    EXPECT_DEATH((void)(dynamic(1, 2) < dynamic(1, 3)), "different precisions");
}
#endif
