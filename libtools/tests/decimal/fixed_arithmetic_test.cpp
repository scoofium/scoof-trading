#include <gtest/gtest.h>

#include <compare>
#include <cstdint>
#include <limits>
#include <optional>
#include <type_traits>

#include "tools/decimal/Fixed.h"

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

    using scoof::SignedFixed;

    constexpr std::int64_t MAX_SIGNED = std::numeric_limits<std::int64_t>::max();
    constexpr std::int64_t MIN_SIGNED = std::numeric_limits<std::int64_t>::min();

    template<std::uint8_t P>
    constexpr SignedFixed<P> signed_fixed(const std::int64_t raw) {
        return SignedFixed<P>(raw, P);
    }

    struct OtherTag;
}

// Everything is usable in constant expressions.
static_assert(fixed<2>(150) + fixed<2>(25) == fixed<2>(175));
static_assert(fixed<2>(150) - fixed<2>(25) == fixed<2>(125));
static_assert(fixed<2>(150) * fixed<4>(20000) == fixed<6>(3000000));
static_assert(fixed<2>(103) / 2 == fixed<2>(52));
static_assert(fixed<2>(100) < fixed<2>(101));
static_assert(scoof::rescale<4>(fixed<2>(150))->raw() == 15000);
static_assert(!scoof::checked_sub(fixed<2>(1), fixed<2>(2)).has_value());
static_assert(dynamic(15, 1) == dynamic(150, 2));
static_assert(scoof::checked_add(dynamic(1, 2), dynamic(2, 3))->raw() == 12);

// At one static precision, values order strongly; carrying it, weakly, as 1.5 is not 1.50.
static_assert(std::is_same_v<decltype(fixed<2>(1) <=> fixed<2>(1)), std::strong_ordering>);
static_assert(std::is_same_v<decltype(dynamic(1, 2) <=> dynamic(1, 2)), std::weak_ordering>);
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

// Signed and unsigned values, and differently tagged ones, do not mix either.
static_assert(Addable<SignedFixed<2>, SignedFixed<2>>);
static_assert(!Addable<SignedFixed<2>, Fixed<2>>);
static_assert(!Multipliable<SignedFixed<2>, Fixed<2>>);
static_assert(Multipliable<SignedFixed<2>, SignedFixed<4>>);
static_assert(!Addable<Fixed<2, std::uint64_t, OtherTag>, Fixed<2>>);
// Tagged values only multiply where an operator* for their tags says so.
static_assert(!Multipliable<Fixed<2, std::uint64_t, OtherTag>, Fixed<2, std::uint64_t, OtherTag>>);
static_assert(Multipliable<Fixed<2, std::uint64_t, OtherTag>, std::uint64_t>);
template<typename T>
concept Negatable = requires(T t) { -t; };
static_assert(Negatable<SignedFixed<2>> && !Negatable<Fixed<2>>);
static_assert(sizeof(SignedFixed<2>) == 8);
static_assert(signed_fixed<2>(150) + signed_fixed<2>(-200) == signed_fixed<2>(-50));
static_assert(SignedFixed<2>::from(-1.25)->raw() == -125);
static_assert(SignedFixed<>::from("-1.25", 2)->raw() == -125);

TEST(FixedArithmetic, AddsAndSubtractsAtTheSamePrecision) {
    EXPECT_EQ(fixed<2>(12345) + fixed<2>(55), fixed<2>(12400));
    EXPECT_EQ(fixed<8>(1) + fixed<8>(0), fixed<8>(1));
    EXPECT_EQ(fixed<2>(12345) - fixed<2>(45), fixed<2>(12300));
    EXPECT_EQ(fixed<2>(7) - fixed<2>(7), fixed<2>(0));
}

TEST(FixedArithmetic, AbsDropsTheSign) {
    EXPECT_EQ(abs(signed_fixed<2>(-125)), signed_fixed<2>(125));
    EXPECT_EQ(abs(signed_fixed<2>(125)), signed_fixed<2>(125));
    EXPECT_EQ(abs(signed_fixed<2>(0)), signed_fixed<2>(0));
    EXPECT_EQ(abs(signed_fixed<0>(MIN_SIGNED + 1)), signed_fixed<0>(MAX_SIGNED));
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

TEST(FixedArithmeticDynamic, ComparesByValueAtAnyPrecision) {
    // 1.5 and 1.50 are equal, and order as equivalent, but are not identical.
    EXPECT_EQ(dynamic(15, 1), dynamic(150, 2));
    EXPECT_EQ(dynamic(15, 1) <=> dynamic(150, 2), std::weak_ordering::equivalent);
    EXPECT_FALSE(scoof::identical(dynamic(15, 1), dynamic(150, 2)));
    EXPECT_TRUE(scoof::identical(dynamic(15, 1), dynamic(15, 1)));
    EXPECT_NE(dynamic(15, 1), dynamic(151, 2));
    EXPECT_LT(dynamic(15, 1), dynamic(151, 2));
    EXPECT_GT(dynamic(16, 1), dynamic(159, 2));
    EXPECT_LT(dynamic(159, 2), dynamic(16, 1));
    // Zero is zero at any precision, however far apart.
    EXPECT_EQ(dynamic(0, 0), dynamic(0, 200));
    EXPECT_LT(dynamic(0, 200), dynamic(1, 254));
}

TEST(FixedArithmeticDynamic, ComparesExactlyBeyondTheRawRange) {
    // MAX_RAW at precision 0 is MAX_RAW * 10^19 raw units at 19: 128 bits, yet compared exactly.
    EXPECT_GT(dynamic(MAX_RAW, 0), dynamic(MAX_RAW, 19));
    EXPECT_LT(dynamic(MAX_RAW, 19), dynamic(MAX_RAW, 0));
    // 1 at precision 0 is 10^19 at 19, which fits; one raw unit more is above it.
    EXPECT_EQ(dynamic(1, 0), dynamic(10'000'000'000'000'000'000u, 19));
    EXPECT_LT(dynamic(1, 0), dynamic(10'000'000'000'000'000'001u, 19));
    // At 20 digits or more apart, any value but zero outweighs the finer one.
    EXPECT_GT(dynamic(1, 0), dynamic(MAX_RAW, 20));
    EXPECT_GT(dynamic(1, 0), dynamic(MAX_RAW, 254));
    EXPECT_LT(dynamic(MAX_RAW, 254), dynamic(1, 0));
}

TEST(SignedFixedDynamic, ComparesByValueAcrossSignsAndPrecisions) {
    EXPECT_EQ(SignedFixed<>(-15, 1), SignedFixed<>(-150, 2));
    EXPECT_LT(SignedFixed<>(-16, 1), SignedFixed<>(-159, 2));
    EXPECT_GT(SignedFixed<>(-159, 2), SignedFixed<>(-16, 1));
    EXPECT_LT(SignedFixed<>(-1, 19), SignedFixed<>(0, 0));
    EXPECT_GT(SignedFixed<>(1, 19), SignedFixed<>(-1, 0));
    EXPECT_LT(SignedFixed<>(MIN_SIGNED, 0), SignedFixed<>(MIN_SIGNED, 1));
    EXPECT_LT(SignedFixed<>(MIN_SIGNED, 0), SignedFixed<>(MIN_SIGNED, 254));
    EXPECT_GT(SignedFixed<>(MAX_SIGNED, 0), SignedFixed<>(MAX_SIGNED, 18));
}

TEST(FixedArithmeticDynamic, MultipliesAddingPrecisions) {
    const auto notional = dynamic(12345, 2) * dynamic(5000, 4);
    EXPECT_EQ(notional, dynamic(61725000, 6));
    EXPECT_EQ(dynamic(103, 2) / 2, dynamic(52, 2));
    EXPECT_EQ(dynamic(1000, 8) * 3u, dynamic(3000, 8));
}

TEST(FixedArithmeticDynamic, CheckedOperationsWorkAtTheFinerPrecision) {
    EXPECT_TRUE(scoof::identical(*scoof::checked_add(dynamic(1, 2), dynamic(2, 2)), dynamic(3, 2)));
    // 0.01 + 0.002 is 0.012, and 0.05 - 0.001 is 0.049, whichever value is the finer.
    EXPECT_TRUE(scoof::identical(*scoof::checked_add(dynamic(1, 2), dynamic(2, 3)), dynamic(12, 3)));
    EXPECT_TRUE(scoof::identical(*scoof::checked_add(dynamic(2, 3), dynamic(1, 2)), dynamic(12, 3)));
    EXPECT_TRUE(scoof::identical(*scoof::checked_sub(dynamic(5, 2), dynamic(1, 3)), dynamic(49, 3)));
    EXPECT_FALSE(scoof::checked_sub(dynamic(1, 3), dynamic(1, 2)).has_value()); // below zero
    EXPECT_FALSE(scoof::checked_add(dynamic(MAX_RAW, 2), dynamic(1, 2)).has_value());
    // The coarser value no longer fits at the finer precision.
    EXPECT_FALSE(scoof::checked_add(dynamic(MAX_RAW / 10 + 1, 0), dynamic(0, 1)).has_value());
    EXPECT_FALSE(scoof::checked_sub(dynamic(MAX_RAW / 10 + 1, 0), dynamic(0, 1)).has_value());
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

TEST(SignedFixed, AddsSubtractsAndNegatesBelowZero) {
    EXPECT_EQ(signed_fixed<2>(10000) - signed_fixed<2>(10050), signed_fixed<2>(-50));
    EXPECT_EQ(signed_fixed<2>(-50) + signed_fixed<2>(30), signed_fixed<2>(-20));
    EXPECT_EQ(-signed_fixed<2>(125), signed_fixed<2>(-125));
    EXPECT_EQ(-signed_fixed<2>(-125), signed_fixed<2>(125));
    auto p = signed_fixed<2>(100);
    p += signed_fixed<2>(5);
    p -= signed_fixed<2>(205);
    EXPECT_EQ(p, signed_fixed<2>(-100));
}

TEST(SignedFixed, OrdersBySignedValue) {
    EXPECT_LT(signed_fixed<2>(-1), signed_fixed<2>(0));
    EXPECT_LT(signed_fixed<2>(MIN_SIGNED), signed_fixed<2>(MAX_SIGNED));
    EXPECT_EQ(signed_fixed<2>(-5) <=> signed_fixed<2>(-5), std::strong_ordering::equal);
}

TEST(SignedFixed, ScalesByACount) {
    // Five ticks of 0.01 below.
    EXPECT_EQ(signed_fixed<2>(1) * -5, signed_fixed<2>(-5));
    EXPECT_EQ(3 * signed_fixed<2>(-7), signed_fixed<2>(-21));
}

TEST(SignedFixed, DividesRoundingHalfAwayFromZero) {
    EXPECT_EQ((signed_fixed<2>(100) + signed_fixed<2>(103)) / 2, signed_fixed<2>(102));
    EXPECT_EQ((signed_fixed<2>(-100) + signed_fixed<2>(-103)) / 2, signed_fixed<2>(-102));
    EXPECT_EQ(signed_fixed<2>(100) / -3, signed_fixed<2>(-33));
    EXPECT_EQ(signed_fixed<2>(-200) / 3, signed_fixed<2>(-67));
    EXPECT_EQ(signed_fixed<2>(-200) / -3, signed_fixed<2>(67));
    EXPECT_EQ(signed_fixed<0>(MIN_SIGNED) / 2, signed_fixed<0>(MIN_SIGNED / 2));
    EXPECT_EQ(signed_fixed<0>(MAX_SIGNED) / -1, signed_fixed<0>(-MAX_SIGNED));
}

TEST(SignedFixed, FromFloatingPointKeepsTheSign) {
    EXPECT_EQ(SignedFixed<2>::from(123.45)->raw(), 12345);
    EXPECT_EQ(SignedFixed<2>::from(-123.45)->raw(), -12345);
    EXPECT_EQ(SignedFixed<0>::from(-0.5)->raw(), -1); // half away from zero
    EXPECT_EQ(SignedFixed<2>::from(-0.0)->raw(), 0);
    EXPECT_FALSE(SignedFixed<2>::from(std::numeric_limits<double>::quiet_NaN()).has_value());
    EXPECT_FALSE(SignedFixed<2>::from(-std::numeric_limits<double>::infinity()).has_value());
    // Fits a Fixed, but not the signed range.
    EXPECT_FALSE(SignedFixed<0>::from(1e19).has_value());
    EXPECT_FALSE(SignedFixed<0>::from(-1e19).has_value());
}

TEST(SignedFixed, FromStringAcceptsALeadingMinus) {
    EXPECT_EQ(SignedFixed<>::from("123.45", 2), SignedFixed<>(12345, 2));
    EXPECT_EQ(SignedFixed<>::from("-123.45", 2), SignedFixed<>(-12345, 2));
    EXPECT_EQ(SignedFixed<>::from("-0.005", 2), SignedFixed<>(-1, 2)); // half away from zero
    EXPECT_EQ(SignedFixed<>::from("-0", 2), SignedFixed<>(0, 2));
    EXPECT_EQ(SignedFixed<>::from("9223372036854775807", 0), SignedFixed<>(MAX_SIGNED, 0));
    EXPECT_EQ(SignedFixed<>::from("-9223372036854775807", 0), SignedFixed<>(-MAX_SIGNED, 0));
}

TEST(SignedFixed, FromStringRejectsMalformedAndOutOfRange) {
    EXPECT_FALSE(SignedFixed<>::from("-", 2).has_value());
    EXPECT_FALSE(SignedFixed<>::from("--1", 2).has_value());
    EXPECT_FALSE(SignedFixed<>::from("+1", 2).has_value());
    EXPECT_FALSE(SignedFixed<>::from("1-", 2).has_value());
    EXPECT_FALSE(SignedFixed<>::from("- 1", 2).has_value());
    // The range is symmetric, so the minimum itself is out.
    EXPECT_FALSE(SignedFixed<>::from("9223372036854775808", 0).has_value());
    EXPECT_FALSE(SignedFixed<>::from("-9223372036854775808", 0).has_value());
    EXPECT_FALSE(SignedFixed<>::from("1", DYNAMIC_PRECISION).has_value());
}

TEST(SignedFixed, CheckedOperationsReportOverflow) {
    EXPECT_EQ(scoof::checked_add(signed_fixed<0>(MAX_SIGNED - 1), signed_fixed<0>(1)), signed_fixed<0>(MAX_SIGNED));
    EXPECT_FALSE(scoof::checked_add(signed_fixed<0>(MAX_SIGNED), signed_fixed<0>(1)).has_value());
    EXPECT_FALSE(scoof::checked_add(signed_fixed<0>(MIN_SIGNED), signed_fixed<0>(-1)).has_value());
    EXPECT_EQ(scoof::checked_sub(signed_fixed<0>(0), signed_fixed<0>(5)), signed_fixed<0>(-5));
    EXPECT_FALSE(scoof::checked_sub(signed_fixed<0>(MIN_SIGNED), signed_fixed<0>(1)).has_value());
    EXPECT_FALSE(scoof::checked_sub(signed_fixed<0>(0), signed_fixed<0>(MIN_SIGNED)).has_value());
    EXPECT_EQ(scoof::checked_mul(signed_fixed<0>(-4), 3), signed_fixed<0>(-12));
    EXPECT_FALSE(scoof::checked_mul(signed_fixed<0>(MAX_SIGNED), 2).has_value());
    EXPECT_FALSE(scoof::checked_mul(signed_fixed<0>(MIN_SIGNED), -1).has_value());
    // At the finer precision: 0.01 + 0.001 is 0.011, and -0.01 - 0.001 is -0.011.
    EXPECT_TRUE(scoof::identical(*scoof::checked_add(SignedFixed<>(1, 2), SignedFixed<>(1, 3)), SignedFixed<>(11, 3)));
    EXPECT_TRUE(scoof::identical(*scoof::checked_sub(SignedFixed<>(-1, 2), SignedFixed<>(1, 3)), SignedFixed<>(-11, 3)));
    // MIN_SIGNED at precision 0 does not fit at precision 1.
    EXPECT_FALSE(scoof::checked_sub(SignedFixed<>(MIN_SIGNED, 0), SignedFixed<>(0, 1)).has_value());
}

TEST(SignedFixed, Rescales) {
    EXPECT_EQ(scoof::rescale<4>(signed_fixed<2>(-12345)), signed_fixed<4>(-1234500));
    EXPECT_EQ(scoof::rescale<2>(signed_fixed<4>(-1234550)), signed_fixed<2>(-12346)); // half away from zero
    EXPECT_EQ(scoof::rescale<2>(signed_fixed<4>(-1234549)), signed_fixed<2>(-12345));
    EXPECT_FALSE(scoof::rescale<1>(signed_fixed<0>(MAX_SIGNED)).has_value());
    EXPECT_FALSE(scoof::rescale<1>(signed_fixed<0>(-MAX_SIGNED)).has_value());
    EXPECT_EQ(scoof::rescale(SignedFixed<>(-15, 1), 3), SignedFixed<>(-1500, 3));
    EXPECT_FALSE(scoof::rescale(SignedFixed<>(1, 1), DYNAMIC_PRECISION).has_value());
}

TEST(SignedFixed, MultipliesKeepingTheSign) {
    EXPECT_EQ(signed_fixed<2>(-150) * signed_fixed<1>(20), signed_fixed<3>(-3000));
    EXPECT_EQ(signed_fixed<2>(-150) * signed_fixed<1>(-20), signed_fixed<3>(3000));
    EXPECT_FALSE(scoof::checked_mul(signed_fixed<0>(MAX_SIGNED), signed_fixed<0>(2)).has_value());
    EXPECT_EQ(scoof::checked_mul(signed_fixed<0>(MIN_SIGNED), signed_fixed<0>(1)), signed_fixed<0>(MIN_SIGNED));
}

TEST(SignedFixed, TheMinimumWorksWhereItFits) {
    // The minimum divided by one, or rescaled to where it fits, is exact.
    EXPECT_EQ(signed_fixed<0>(MIN_SIGNED) / 1, signed_fixed<0>(MIN_SIGNED));
    EXPECT_EQ(signed_fixed<0>(MIN_SIGNED) / 2, signed_fixed<0>(MIN_SIGNED / 2));
    EXPECT_EQ(scoof::rescale<0>(signed_fixed<0>(MIN_SIGNED)), signed_fixed<0>(MIN_SIGNED));
    EXPECT_EQ(scoof::rescale<0>(signed_fixed<2>(MIN_SIGNED)), signed_fixed<0>(-92233720368547758));
    EXPECT_FALSE(scoof::rescale<1>(signed_fixed<0>(MIN_SIGNED)).has_value());
    EXPECT_EQ(scoof::checked_sub(signed_fixed<0>(-MAX_SIGNED), signed_fixed<0>(1)), signed_fixed<0>(MIN_SIGNED));
}

TEST(FixedArithmetic, CountsOfAnyIntegerType) {
    EXPECT_EQ(fixed<2>(100) * std::uint8_t{3}, fixed<2>(300));
    EXPECT_EQ(fixed<2>(100) * 3ll, fixed<2>(300));
    EXPECT_EQ(signed_fixed<2>(100) * -3, signed_fixed<2>(-300));
    EXPECT_EQ(signed_fixed<2>(100) * 3u, signed_fixed<2>(300));
    EXPECT_EQ(fixed<2>(300) / std::uint16_t{3}, fixed<2>(100));
    EXPECT_EQ(signed_fixed<2>(300) / -3, signed_fixed<2>(-100));
}

TEST(FixedArithmetic, CheckedMulRejectsACountOutOfTheRawRange) {
    // A negative count was converted to a huge unsigned one before.
    EXPECT_FALSE(scoof::checked_mul(fixed<0>(1), -1).has_value());
    EXPECT_FALSE(scoof::checked_mul(signed_fixed<0>(1), MAX_RAW).has_value());
    EXPECT_EQ(scoof::checked_mul(signed_fixed<0>(-2), 4u), signed_fixed<0>(-8));
}

#ifndef NDEBUG
// The unchecked operators assert their preconditions in debug builds.
TEST(FixedArithmeticDeathTest, UncheckedOperatorsAssertTheirPreconditions) {
    EXPECT_DEATH((void)(fixed<0>(MAX_RAW) + fixed<0>(1)), "overflowed");
    EXPECT_DEATH((void)(fixed<0>(1) - fixed<0>(2)), "below zero");
    EXPECT_DEATH((void)(fixed<0>(MAX_RAW) * fixed<0>(2)), "overflowed");
    EXPECT_DEATH((void)(fixed<0>(1) / 0), "division by zero");
    EXPECT_DEATH((void)(dynamic(1, 2) + dynamic(1, 3)), "different precisions");
    EXPECT_DEATH((void)(signed_fixed<0>(MAX_SIGNED) + signed_fixed<0>(1)), "overflowed");
    EXPECT_DEATH((void)(signed_fixed<0>(MIN_SIGNED) - signed_fixed<0>(1)), "overflowed");
    EXPECT_DEATH((void)(-signed_fixed<0>(MIN_SIGNED)), "negation overflowed");
    EXPECT_DEATH((void)(signed_fixed<0>(MIN_SIGNED) / -1), "division overflowed");
    EXPECT_DEATH((void)(signed_fixed<0>(MAX_SIGNED) * signed_fixed<0>(2)), "overflowed");
    EXPECT_DEATH((void)(SignedFixed<>(1, 2) + SignedFixed<>(1, 3)), "different precisions");
    // A count the raw type cannot hold, which used to wrap silently.
    EXPECT_DEATH((void)(fixed<0>(1) * -1), "count out of the raw range");
    EXPECT_DEATH((void)(fixed<0>(100) / -1), "count out of the raw range");
    EXPECT_DEATH((void)(signed_fixed<0>(1) * MAX_RAW), "count out of the raw range");
}
#endif

// ---- mul_div: a share of an amount, through 128 bits ----------------------------------------

static_assert(scoof::details::mul_div_rounded<std::int64_t>(10, 1, 3) == 3);
static_assert(scoof::details::mul_div_rounded<std::int64_t>(10, 2, 3) == 7);   // 6.67
static_assert(scoof::details::mul_div_rounded<std::int64_t>(-10, 2, 3) == -7); // half away from zero, mirrored
static_assert(scoof::details::mul_div_rounded<std::int64_t>(15, 1, 10) == 2);  // 1.5 up
static_assert(scoof::details::mul_div_rounded<std::int64_t>(-15, 1, 10) == -2);

TEST(FixedMulDiv, TheProductMayExceed64Bits) {
    constexpr std::uint64_t MAX = std::numeric_limits<std::uint64_t>::max();
    std::uint64_t out = 0;
    // MAX * MAX / MAX: the product needs 128 bits, the quotient does not.
    ASSERT_TRUE(scoof::details::mul_div_half_up(MAX, MAX, MAX, out));
    EXPECT_EQ(out, MAX);
    // A cost of 9e18 at precision 10, three quarters of it: 9e18 * 3 overflows 64 bits.
    ASSERT_TRUE(scoof::details::mul_div_half_up(9'000'000'000'000'000'000u, 3, 4, out));
    EXPECT_EQ(out, 6'750'000'000'000'000'000u);
    // A quotient past 64 bits does not fit, and leaves `out` as it was.
    out = 7;
    EXPECT_FALSE(scoof::details::mul_div_half_up(MAX, 2, 1, out));
    EXPECT_EQ(out, 7u);
    // Nor does rounding up past the maximum.
    EXPECT_FALSE(scoof::details::mul_div_half_up(MAX, 3, 2, out));
    // Signed: the result must fit the signed range, which reaches one further below zero.
    EXPECT_EQ(scoof::details::mul_div_rounded<std::int64_t>(std::numeric_limits<std::int64_t>::min(), 1, 1), std::numeric_limits<std::int64_t>::min());
    EXPECT_FALSE(scoof::details::mul_div_rounded<std::int64_t>(std::numeric_limits<std::int64_t>::max(), 2, 1));
}

#ifdef __SIZEOF_INT128__
TEST(FixedMulDiv, MatchesNative128BitArithmetic) {
    __extension__ using U128 = unsigned __int128;
    std::uint64_t state = 0x9E37'79B9'7F4A'7C15;
    const auto next = [&] {
        // splitmix64, with magnitudes of every size, not only near the maximum.
        state += 0x9E37'79B9'7F4A'7C15;
        std::uint64_t z = state;
        z = (z ^ (z >> 30)) * 0xBF58'476D'1CE4'E5B9;
        z = (z ^ (z >> 27)) * 0x94D0'49BB'1331'11EB;
        z ^= z >> 31;
        return z >> (z % 64);
    };
    for (int i = 0; i < 200'000; ++i) {
        const std::uint64_t value = next();
        const std::uint64_t multiplier = next();
        const std::uint64_t divisor = next() | 1;
        // Checked by multiplying only, as 128-bit division needs a runtime helper not every
        // toolchain links: the rounded quotient q is right when q * divisor is within half a
        // divisor of the product, below it strictly, above it at most.
        const U128 product = U128{value} * multiplier;
        const U128 max = std::numeric_limits<std::uint64_t>::max();
        const bool fits_expected = product < max * divisor + (U128{divisor} + 1) / 2;
        std::uint64_t out = 0;
        const bool fits = scoof::details::mul_div_half_up(value, multiplier, divisor, out);
        ASSERT_EQ(fits, fits_expected) << value << " * " << multiplier << " / " << divisor;
        if (fits) {
            const U128 back = U128{out} * divisor;
            const bool rounded_down = back <= product && 2 * (product - back) < divisor;
            const bool rounded_up = back > product && 2 * (back - product) <= divisor;
            ASSERT_TRUE(rounded_down || rounded_up) << value << " * " << multiplier << " / " << divisor << " gave " << out;
        }
    }
}
#endif
