// Tests for product_at() and quotient_at(): values worked out at a precision, rounded once.

#include <gtest/gtest.h>

#include <cstdint>
#include <format>
#include <limits>
#include <optional>

#include "tools/decimal/Fixed.h"
#include "tools/decimal/FixedScaled.h"

namespace {
    using scoof::DYNAMIC_PRECISION;
    using scoof::Fixed;
    using scoof::SignedFixed;
    using scoof::product_at;
    using scoof::quotient_at;

    constexpr std::uint64_t MAX_RAW = std::numeric_limits<std::uint64_t>::max();
    constexpr std::int64_t MAX_SIGNED = std::numeric_limits<std::int64_t>::max();
    constexpr std::int64_t MIN_SIGNED = std::numeric_limits<std::int64_t>::min();

    // Whether `value` holds exactly `expected`, the same digits at the same precision.
    template<typename V>
    testing::AssertionResult holds(const std::optional<V> value, const V expected) {
        if (!value) {
            return testing::AssertionFailure() << std::format("nothing, not {}", expected);
        }
        if (!scoof::identical(*value, expected)) {
            return testing::AssertionFailure() << std::format("{}, not {}", *value, expected);
        }
        return testing::AssertionSuccess();
    }
}

// Usable in constant expressions.
static_assert(product_at<Fixed<>>(2, Fixed<>(150, 2), Fixed<>(3, 0))->raw() == 450);
static_assert(quotient_at<Fixed<>>(2, Fixed<>(1, 0), Fixed<>(3, 0))->raw() == 33);

TEST(ProductAt, ScalesTheExactProductToThePrecision) {
    // 65000.5 * 0.100 = 6500.05, finer than it was and coarser.
    EXPECT_TRUE(holds(product_at<Fixed<>>(8, Fixed<>(650005, 1), Fixed<>(100, 3)), Fixed<>(650005000000, 8)));
    EXPECT_TRUE(holds(product_at<Fixed<>>(1, Fixed<>(650005, 1), Fixed<>(100, 3)), Fixed<>(65001, 1)));
    EXPECT_TRUE(holds(product_at<Fixed<>>(0, Fixed<>(650005, 1), Fixed<>(100, 3)), Fixed<>(6500, 0)));
}

TEST(ProductAt, RoundsOnceHalfAwayFromZero) {
    // 1.00 * 4999.99999960 * 0.000001 is 0.0049999999996: 0.00. Rounded at the notional's 10
    // digits first, it would be 0.0050000000, and then 0.01.
    EXPECT_TRUE(holds(product_at<SignedFixed<>>(2, SignedFixed<>(100, 2), Fixed<>(499999999960, 8), SignedFixed<>(1, 6)), SignedFixed<>(0, 2)));
    // 0.005 exactly is half a cent: away from zero, either way.
    EXPECT_TRUE(holds(product_at<SignedFixed<>>(2, SignedFixed<>(100, 2), Fixed<>(500000000000, 8), SignedFixed<>(1, 6)), SignedFixed<>(1, 2)));
    EXPECT_TRUE(holds(product_at<SignedFixed<>>(2, SignedFixed<>(100, 2), Fixed<>(500000000000, 8), SignedFixed<>(-1, 6)), SignedFixed<>(-1, 2)));
    EXPECT_TRUE(holds(product_at<SignedFixed<>>(2, SignedFixed<>(-100, 2), Fixed<>(500000000000, 8), SignedFixed<>(-1, 6)), SignedFixed<>(1, 2)));
}

TEST(ProductAt, KeepsWhatGoesBeyond128BitsOnTheWay) {
    // (2^64 - 1)^3 at 10^-57 is 6.27710173538668..., though the product takes 192 bits.
    const Fixed<> max(MAX_RAW, 19);
    EXPECT_TRUE(holds(product_at<Fixed<>>(0, max, max, max), Fixed<>(6, 0)));
    EXPECT_TRUE(holds(product_at<Fixed<>>(10, max, max, max), Fixed<>(62771017354, 10)));
    // A notional over the 64-bit raw at the sum of the precisions, but not at the currency's.
    EXPECT_FALSE(scoof::checked_mul(Fixed<>(MAX_RAW, 2), Fixed<>(100, 8)).has_value());
    EXPECT_TRUE(holds(product_at<Fixed<>>(2, Fixed<>(MAX_RAW, 2), Fixed<>(100, 8)), Fixed<>(MAX_RAW / 1'000'000 + 1, 2))); // ...551615 * 10^-6, rounded up
}

TEST(ProductAt, NothingOutOfTheResultsRange) {
    EXPECT_FALSE(product_at<Fixed<>>(0, Fixed<>(MAX_RAW, 0), Fixed<>(2, 0)).has_value());
    EXPECT_FALSE(product_at<Fixed<>>(200, Fixed<>(1, 0), Fixed<>(1, 0)).has_value());
    EXPECT_FALSE(product_at<Fixed<>>(DYNAMIC_PRECISION, Fixed<>(1, 0), Fixed<>(1, 0)).has_value());
    // Below zero for an unsigned result; but zero is zero, whatever its sign.
    EXPECT_FALSE(product_at<Fixed<>>(0, SignedFixed<>(-1, 0), Fixed<>(1, 0)).has_value());
    EXPECT_TRUE(holds(product_at<Fixed<>>(0, SignedFixed<>(-1, 0), Fixed<>(0, 0)), Fixed<>(0, 0)));
    // The signed range reaches one further below zero than above.
    EXPECT_TRUE(holds(product_at<SignedFixed<>>(0, SignedFixed<>(MIN_SIGNED, 0), SignedFixed<>(1, 0)), SignedFixed<>(MIN_SIGNED, 0)));
    EXPECT_FALSE(product_at<SignedFixed<>>(0, SignedFixed<>(MIN_SIGNED, 0), SignedFixed<>(-1, 0)).has_value());
    EXPECT_TRUE(holds(product_at<SignedFixed<>>(0, SignedFixed<>(MAX_SIGNED, 0), SignedFixed<>(-1, 0)), SignedFixed<>(-MAX_SIGNED, 0)));
}

TEST(ProductAt, ScalesByAnyPowerOfTen) {
    // 10^-400 rounds to nothing, and zero fits at any precision.
    EXPECT_TRUE(holds(product_at<Fixed<>>(0, Fixed<>(1, 200), Fixed<>(1, 200)), Fixed<>(0, 0)));
    EXPECT_TRUE(holds(product_at<Fixed<>>(200, Fixed<>(0, 0), Fixed<>(5, 0)), Fixed<>(0, 200)));
    EXPECT_TRUE(holds(product_at<Fixed<>>(254, Fixed<>(1, 254), Fixed<>(1, 0)), Fixed<>(1, 254)));
}

TEST(QuotientAt, DividesAtThePrecisionRoundingOnce) {
    EXPECT_TRUE(holds(quotient_at<Fixed<>>(2, Fixed<>(1, 0), Fixed<>(3, 0)), Fixed<>(33, 2)));
    EXPECT_TRUE(holds(quotient_at<Fixed<>>(2, Fixed<>(2, 0), Fixed<>(3, 0)), Fixed<>(67, 2)));
    // 0.749 / 3 is 0.24966...: 0.2, where 0.250 first would make 0.3.
    EXPECT_TRUE(holds(quotient_at<Fixed<>>(1, Fixed<>(749, 3), Fixed<>(3, 0)), Fixed<>(2, 1)));
    // A dividend coarser than the divisor: 1 / 0.00000003.
    EXPECT_TRUE(holds(quotient_at<Fixed<>>(2, Fixed<>(1, 0), Fixed<>(3, 8)), Fixed<>(3333333333, 2)));
    // -2.5 is -3 at no digits, away from zero.
    EXPECT_TRUE(holds(quotient_at<SignedFixed<>>(0, SignedFixed<>(-5, 0), SignedFixed<>(2, 0)), SignedFixed<>(-3, 0)));
    EXPECT_TRUE(holds(quotient_at<SignedFixed<>>(1, SignedFixed<>(-5, 0), SignedFixed<>(-2, 0)), SignedFixed<>(25, 1)));
}

TEST(QuotientAt, NothingForAZeroDivisorOrOutOfRange) {
    EXPECT_FALSE(quotient_at<Fixed<>>(2, Fixed<>(1, 0), Fixed<>(0, 5)).has_value());
    // (2^64 - 1) / ((2^64 - 1) * 10^-19) is 10^19, which fits; ten times that does not.
    EXPECT_TRUE(holds(quotient_at<Fixed<>>(0, Fixed<>(MAX_RAW, 0), Fixed<>(MAX_RAW, 19)), Fixed<>(10'000'000'000'000'000'000u, 0)));
    EXPECT_FALSE(quotient_at<Fixed<>>(1, Fixed<>(MAX_RAW, 0), Fixed<>(MAX_RAW, 19)).has_value());
    // A tiny dividend over a divisor scaled past 256 bits rounds to zero.
    EXPECT_TRUE(holds(quotient_at<Fixed<>>(0, Fixed<>(1, 254), Fixed<>(1, 0)), Fixed<>(0, 0)));
}
