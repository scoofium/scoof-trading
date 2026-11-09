#include <gtest/gtest.h>

#include <cmath>
#include <cstdint>
#include <limits>

#include "tools/decimal/DynamicPrecision.h"
#include "tools/decimal/Fixed.h"
#include "tools/decimal/FixedDouble.h"
#include "tools/decimal/FixedValue.h"

namespace {
    using scoof::DYNAMIC_PRECISION;
    using scoof::Fixed;
    using scoof::FixedValue;
    using scoof::SignedFixedValue;
    using scoof::to_double;

    using Signed = Fixed<DYNAMIC_PRECISION, SignedFixedValue>;

    // Of a precision fixed when it compiles, and of one chosen as it runs, alike.
    static_assert(to_double(Fixed<1>(15)) == 1.5);
    static_assert(to_double(Fixed<>(15, 1)) == 1.5);
}

TEST(FixedDoubleTest, AWholeNumberIsExact) {
    EXPECT_EQ(to_double(Fixed<>(67000, 0)), 67000.0);
    EXPECT_EQ(to_double(Fixed<>(670000, 1)), 67000.0);
    EXPECT_EQ(to_double(Fixed<>(67000'00000000, 8)), 67000.0);
    EXPECT_EQ(to_double(Fixed<>(0, 8)), 0.0);
}

TEST(FixedDoubleTest, AFractionIsTheNearestDouble) {
    // The double each literal is, which is the one nearest its decimal: the conversion rounds
    // once, as the literal does.
    EXPECT_EQ(to_double(Fixed<>(670022, 1)), 67002.2);
    EXPECT_EQ(to_double(Fixed<>(3, 1)), 0.3);
    EXPECT_EQ(to_double(Fixed<2>(12345)), 123.45);
    EXPECT_EQ(to_double(Fixed<>(12345, 3)), 12.345);
    EXPECT_EQ(to_double(Fixed<>(1, 8)), 1e-8);
    // At the finest precision there is, a Fixed's 18 digits after the point.
    EXPECT_EQ(to_double(Fixed<>(1, 18)), 1e-18);
    EXPECT_EQ(to_double(Fixed<>(123456789012345678, 18)), 0.123456789012345678);
}

TEST(FixedDoubleTest, ASignedValueKeepsItsSign) {
    EXPECT_EQ(to_double(Signed(-12345, 2)), -123.45);
    EXPECT_EQ(to_double(Signed(-1, 8)), -1e-8);
    EXPECT_EQ(to_double(Signed(12345, 2)), 123.45);
    EXPECT_EQ(to_double(Signed(std::numeric_limits<SignedFixedValue>::min() + 1, 0)), -9223372036854775807.0);
}

TEST(FixedDoubleTest, ARawValueBeyondADoublesDigitsIsRounded) {
    // 2^53 + 1 has no double; its nearest is 2^53.
    constexpr FixedValue past = (FixedValue{1} << 53) + 1;
    EXPECT_EQ(to_double(Fixed<>(past, 0)), 9007199254740992.0);
    // The largest raw value is still a finite double, near it.
    const double largest = to_double(Fixed<>(std::numeric_limits<FixedValue>::max(), 0));
    EXPECT_TRUE(std::isfinite(largest));
    EXPECT_EQ(largest, 18446744073709551616.0);
    EXPECT_NEAR(to_double(Fixed<>(std::numeric_limits<FixedValue>::max(), 18)), 18.446744073709551615, 1e-14);
}
