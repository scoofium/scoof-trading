#include <gtest/gtest.h>

#include <limits>
#include <optional>
#include <string>
#include <string_view>

#include "decimal/Fixed.h"

static_assert(sizeof(scoof::Fixed<4>) == 8);

// from must be usable in constant expressions.
static_assert(scoof::Fixed<4>::from(1.5)->raw() == 15000);
static_assert(scoof::Fixed<0>::from(42.0)->raw() == 42);
static_assert(!scoof::Fixed<4>::from(-1.0).has_value());
static_assert(scoof::Fixed<4>::from(1.5f)->raw() == 15000);
static_assert(!scoof::Fixed<4>::from(-1.0f).has_value());
static_assert(scoof::Fixed<>::from("1.5", 4)->raw() == 15000);
static_assert(!scoof::Fixed<>::from("oops", 4).has_value());

// The two overloads are constrained to opposite halves of the precision split.
template<typename T>
concept HasFloatFrom = requires { T::from(1.0); };
template<typename T>
concept HasStringFrom = requires { T::from(std::string_view(), std::uint8_t{}); };

static_assert(HasFloatFrom<scoof::Fixed<4>>);
static_assert(!HasStringFrom<scoof::Fixed<4>>);
static_assert(HasStringFrom<scoof::Fixed<>>);
static_assert(!HasFloatFrom<scoof::Fixed<>>);

TEST(Fixed, CanConstructStaticPrecision) {
    const scoof::Fixed<4> price(123, 4);
    EXPECT_EQ(sizeof(price), 8);
}

TEST(Fixed, FromFpScalesByPrecision) {
    EXPECT_EQ(scoof::Fixed<0>::from(7.0)->raw(), 7u);
    EXPECT_EQ(scoof::Fixed<2>::from(7.0)->raw(), 700u);
    EXPECT_EQ(scoof::Fixed<4>::from(7.0)->raw(), 70000u);
    EXPECT_EQ(scoof::Fixed<8>::from(7.0)->raw(), 700000000u);
}

TEST(Fixed, FromFpKeepsFractionalDigits) {
    EXPECT_EQ(scoof::Fixed<2>::from(123.45)->raw(), 12345u);
    EXPECT_EQ(scoof::Fixed<4>::from(0.0001)->raw(), 1u);
    EXPECT_EQ(scoof::Fixed<8>::from(0.00000001)->raw(), 1u);
    EXPECT_EQ(scoof::Fixed<2>::from(0.5)->raw(), 50u);
}

TEST(Fixed, FromFpDropsDigitsBelowPrecision) {
    // 0.005 is half a tick at precision 2, so it rounds up; 0.0001 rounds away.
    EXPECT_EQ(scoof::Fixed<2>::from(1.004)->raw(), 100u);
    EXPECT_EQ(scoof::Fixed<2>::from(1.0001)->raw(), 100u);
    EXPECT_EQ(scoof::Fixed<4>::from(1e-9)->raw(), 0u);
}

TEST(Fixed, FromFpRoundsHalfUp) {
    EXPECT_EQ(scoof::Fixed<0>::from(0.5)->raw(), 1u);
    EXPECT_EQ(scoof::Fixed<0>::from(3.5)->raw(), 4u);
    EXPECT_EQ(scoof::Fixed<0>::from(3.4)->raw(), 3u);
    EXPECT_EQ(scoof::Fixed<1>::from(0.25)->raw(), 3u);
    EXPECT_EQ(scoof::Fixed<1>::from(0.75)->raw(), 8u);
}

TEST(Fixed, FromFpAcceptsZero) {
    const std::optional<scoof::Fixed<4>> zero = scoof::Fixed<4>::from(0.0);
    ASSERT_TRUE(zero.has_value());
    EXPECT_EQ(zero->raw(), 0u);

    const std::optional<scoof::Fixed<4>> negative_zero = scoof::Fixed<4>::from(-0.0);
    ASSERT_TRUE(negative_zero.has_value());
    EXPECT_EQ(negative_zero->raw(), 0u);
}

TEST(Fixed, FromFpRejectsNegative) {
    EXPECT_FALSE(scoof::Fixed<4>::from(-1.0).has_value());
    EXPECT_FALSE(scoof::Fixed<4>::from(-0.00001).has_value());
    EXPECT_FALSE(scoof::Fixed<4>::from(-std::numeric_limits<double>::infinity()).has_value());
    EXPECT_FALSE(scoof::Fixed<4>::from(std::numeric_limits<double>::lowest()).has_value());
}

TEST(Fixed, FromFpRejectsNan) {
    EXPECT_FALSE(scoof::Fixed<4>::from(std::numeric_limits<double>::quiet_NaN()).has_value());
    EXPECT_FALSE(scoof::Fixed<4>::from(std::numeric_limits<double>::signaling_NaN()).has_value());
}

TEST(Fixed, FromFpRejectsValuesAboveRawRange) {
    EXPECT_FALSE(scoof::Fixed<4>::from(std::numeric_limits<double>::infinity()).has_value());
    EXPECT_FALSE(scoof::Fixed<4>::from(std::numeric_limits<double>::max()).has_value());
    // 1e18 fits without scaling but overflows once scaled by 10^4.
    EXPECT_EQ(scoof::Fixed<0>::from(1e18)->raw(), 1000000000000000000u);
    EXPECT_FALSE(scoof::Fixed<4>::from(1e18).has_value());
}

TEST(Fixed, FromFpHandlesLargeFixedsNearTheLimit) {
    // 2^63 is exactly representable as a double and stays inside the raw range.
    EXPECT_EQ(scoof::Fixed<0>::from(9223372036854775808.0)->raw(), 9223372036854775808u);
}

TEST(Fixed, FromFpAcceptsFloat) {
    EXPECT_EQ(scoof::Fixed<0>::from(7.0f)->raw(), 7u);
    EXPECT_EQ(scoof::Fixed<2>::from(7.0f)->raw(), 700u);
    EXPECT_EQ(scoof::Fixed<8>::from(7.0f)->raw(), 700000000u);
    EXPECT_EQ(scoof::Fixed<2>::from(123.45f)->raw(), 12345u);
    EXPECT_EQ(scoof::Fixed<4>::from(0.1f)->raw(), 1000u);
    EXPECT_EQ(scoof::Fixed<8>::from(0.00000001f)->raw(), 1u);
}

TEST(Fixed, FromFpRoundsFloatHalfUp) {
    EXPECT_EQ(scoof::Fixed<0>::from(0.5f)->raw(), 1u);
    EXPECT_EQ(scoof::Fixed<0>::from(3.5f)->raw(), 4u);
    EXPECT_EQ(scoof::Fixed<0>::from(3.4f)->raw(), 3u);
    EXPECT_EQ(scoof::Fixed<1>::from(0.25f)->raw(), 3u);
    EXPECT_EQ(scoof::Fixed<2>::from(1.004f)->raw(), 100u);
}

TEST(Fixed, FromFpAcceptsFloatZero) {
    const std::optional<scoof::Fixed<4>> zero = scoof::Fixed<4>::from(0.0f);
    ASSERT_TRUE(zero.has_value());
    EXPECT_EQ(zero->raw(), 0u);

    const std::optional<scoof::Fixed<4>> negative_zero = scoof::Fixed<4>::from(-0.0f);
    ASSERT_TRUE(negative_zero.has_value());
    EXPECT_EQ(negative_zero->raw(), 0u);
}

TEST(Fixed, FromFpRejectsNegativeFloat) {
    EXPECT_FALSE(scoof::Fixed<4>::from(-1.0f).has_value());
    EXPECT_FALSE(scoof::Fixed<4>::from(-0.00001f).has_value());
    EXPECT_FALSE(scoof::Fixed<4>::from(-std::numeric_limits<float>::infinity()).has_value());
    EXPECT_FALSE(scoof::Fixed<4>::from(std::numeric_limits<float>::lowest()).has_value());
}

TEST(Fixed, FromFpRejectsFloatNan) {
    EXPECT_FALSE(scoof::Fixed<4>::from(std::numeric_limits<float>::quiet_NaN()).has_value());
    EXPECT_FALSE(scoof::Fixed<4>::from(std::numeric_limits<float>::signaling_NaN()).has_value());
}

TEST(Fixed, FromFpRejectsFloatValuesAboveRawRange) {
    EXPECT_FALSE(scoof::Fixed<0>::from(std::numeric_limits<float>::infinity()).has_value());
    EXPECT_FALSE(scoof::Fixed<0>::from(std::numeric_limits<float>::max()).has_value());
    EXPECT_FALSE(scoof::Fixed<4>::from(1e18f).has_value());
}

TEST(Fixed, FromFpFlushesTinyFloatsToZero) {
    EXPECT_EQ(scoof::Fixed<4>::from(1e-9f)->raw(), 0u);
    EXPECT_EQ(scoof::Fixed<4>::from(std::numeric_limits<float>::min())->raw(), 0u);
    EXPECT_EQ(scoof::Fixed<4>::from(std::numeric_limits<float>::denorm_min())->raw(), 0u);
}

TEST(Fixed, FromFpCarriesFloatPrecisionLoss) {
    // 16777217 (2^24 + 1) has no float representation and lands on 16777216 before
    // scaling, so the float overload legitimately differs from the double one.
    EXPECT_EQ(scoof::Fixed<2>::from(16777217.0f)->raw(), 1677721600u);
    EXPECT_EQ(scoof::Fixed<2>::from(16777217.0)->raw(), 1677721700u);
}

TEST(Fixed, FromFpAcceptsLongDouble) {
    EXPECT_EQ(scoof::Fixed<2>::from(7.0L)->raw(), 700u);
    EXPECT_EQ(scoof::Fixed<0>::from(0.5L)->raw(), 1u);
    EXPECT_FALSE(scoof::Fixed<4>::from(-1.0L).has_value());
    EXPECT_FALSE(scoof::Fixed<4>::from(std::numeric_limits<long double>::quiet_NaN()).has_value());
}

TEST(Fixed, FromStringParsesIntegerAndFraction) {
    EXPECT_EQ(scoof::Fixed<>::from("123.45", 2)->raw(), 12345u);
    EXPECT_EQ(scoof::Fixed<>::from("7", 2)->raw(), 700u);
    EXPECT_EQ(scoof::Fixed<>::from("1.5", 4)->raw(), 15000u);
    EXPECT_EQ(scoof::Fixed<>::from("0.00000001", 8)->raw(), 1u);
    EXPECT_EQ(scoof::Fixed<>::from("42", 0)->raw(), 42u);
}

TEST(Fixed, FromStringAcceptsZeroAndLeadingZeros) {
    EXPECT_EQ(scoof::Fixed<>::from("0", 4)->raw(), 0u);
    EXPECT_EQ(scoof::Fixed<>::from("0.0000", 4)->raw(), 0u);
    EXPECT_EQ(scoof::Fixed<>::from("000123.45", 2)->raw(), 12345u);
    EXPECT_EQ(scoof::Fixed<>::from("00", 2)->raw(), 0u);
}

TEST(Fixed, FromStringPadsAndDropsToPrecision) {
    // Fewer digits than the scale are zero padded, extra digits are dropped.
    EXPECT_EQ(scoof::Fixed<>::from("1.2", 4)->raw(), 12000u);
    EXPECT_EQ(scoof::Fixed<>::from("1.2300", 2)->raw(), 123u);
    EXPECT_EQ(scoof::Fixed<>::from("1.2349", 2)->raw(), 123u);
    EXPECT_EQ(scoof::Fixed<>::from("3.4", 0)->raw(), 3u);
}

TEST(Fixed, FromStringRoundsHalfUp) {
    EXPECT_EQ(scoof::Fixed<>::from("1.005", 2)->raw(), 101u);
    EXPECT_EQ(scoof::Fixed<>::from("1.0049", 2)->raw(), 100u);
    EXPECT_EQ(scoof::Fixed<>::from("0.5", 0)->raw(), 1u);
    EXPECT_EQ(scoof::Fixed<>::from("3.7", 0)->raw(), 4u);
    // A carry that ripples through every digit of the scaled value.
    EXPECT_EQ(scoof::Fixed<>::from("0.999", 2)->raw(), 100u);
}

TEST(Fixed, FromStringIsExactWhereDoubleIsNot) {
    // 1.005 is really 1.00499999... as a double, so the two overloads disagree by a tick.
    EXPECT_EQ(scoof::Fixed<>::from("1.005", 2)->raw(), 101u);
    EXPECT_EQ(scoof::Fixed<2>::from(1.005)->raw(), 100u);
    EXPECT_EQ(scoof::Fixed<>::from("0.145", 2)->raw(), 15u);
    EXPECT_EQ(scoof::Fixed<2>::from(0.145)->raw(), 14u);
}

TEST(Fixed, FromStringRejectsMalformedInput) {
    EXPECT_FALSE(scoof::Fixed<>::from("", 2).has_value());
    EXPECT_FALSE(scoof::Fixed<>::from(".", 2).has_value());
    EXPECT_FALSE(scoof::Fixed<>::from("1.", 2).has_value());
    EXPECT_FALSE(scoof::Fixed<>::from(".5", 2).has_value());
    EXPECT_FALSE(scoof::Fixed<>::from("1.2.3", 2).has_value());
    EXPECT_FALSE(scoof::Fixed<>::from("1,5", 2).has_value());
    EXPECT_FALSE(scoof::Fixed<>::from("abc", 2).has_value());
    EXPECT_FALSE(scoof::Fixed<>::from("1e5", 2).has_value());
    EXPECT_FALSE(scoof::Fixed<>::from("0x10", 2).has_value());
    EXPECT_FALSE(scoof::Fixed<>::from("nan", 2).has_value());
    EXPECT_FALSE(scoof::Fixed<>::from("inf", 2).has_value());
}

TEST(Fixed, FromStringRejectsSignsAndWhitespace) {
    EXPECT_FALSE(scoof::Fixed<>::from("-1.5", 2).has_value());
    EXPECT_FALSE(scoof::Fixed<>::from("-0.0", 2).has_value());
    EXPECT_FALSE(scoof::Fixed<>::from("+1.5", 2).has_value());
    EXPECT_FALSE(scoof::Fixed<>::from(" 1.5", 2).has_value());
    EXPECT_FALSE(scoof::Fixed<>::from("1.5 ", 2).has_value());
    EXPECT_FALSE(scoof::Fixed<>::from("1.5\n", 2).has_value());
}

TEST(Fixed, FromStringRejectsOverflow) {
    // One past the raw range, then a value whose scaling overflows it.
    EXPECT_FALSE(scoof::Fixed<>::from("18446744073709551616", 0).has_value());
    EXPECT_FALSE(scoof::Fixed<>::from("184467440737095516", 8).has_value());
    EXPECT_FALSE(scoof::Fixed<>::from("99999999999999999999999", 4).has_value());
    // Exactly the raw maximum, so the half-up carry has nowhere to go.
    EXPECT_FALSE(scoof::Fixed<>::from("18446744073709551615.5", 0).has_value());
}

TEST(Fixed, FromStringParsesTheFullRawRangeExactly) {
    constexpr std::uint64_t max_raw = std::numeric_limits<std::uint64_t>::max();

    EXPECT_EQ(scoof::Fixed<>::from("18446744073709551615", 0)->raw(), max_raw);
    // The same value reached through scaling; a double round trip could not hold it.
    EXPECT_EQ(scoof::Fixed<>::from("1844674407370955161.5", 1)->raw(), max_raw);
    EXPECT_EQ(scoof::Fixed<>::from("1", 19)->raw(), 10000000000000000000u);
}

TEST(Fixed, FromStringScalesToThePrecisionArgument) {
    EXPECT_EQ(scoof::Fixed<>::from("1.23", 2)->raw(), 123u);
    EXPECT_EQ(scoof::Fixed<>::from("1.23", 4)->raw(), 12300u);
    EXPECT_EQ(scoof::Fixed<>::from("1.23", 0)->raw(), 1u);
    EXPECT_EQ(scoof::Fixed<>::from("1.5", 0)->raw(), 2u);
}

TEST(Fixed, FromStringRejectsTheDynamicPrecisionSentinel) {
    EXPECT_FALSE(scoof::Fixed<>::from("1.5", scoof::DYNAMIC_PRECISION).has_value());
    EXPECT_FALSE(scoof::Fixed<>::from("0", scoof::DYNAMIC_PRECISION).has_value());
}

TEST(Fixed, FromStringRespectsViewBounds) {
    // Not NUL terminated, and shorter than the buffer it points into.
    const char buffer[] = "123.45";
    EXPECT_EQ(scoof::Fixed<>::from(std::string_view(buffer, 3), 2)->raw(), 12300u);
    EXPECT_EQ(scoof::Fixed<>::from(std::string_view(buffer, 5), 2)->raw(), 12340u);
}

TEST(Fixed, FromStringAcceptsStdString) {
    const std::string price = "123.45";
    EXPECT_EQ(scoof::Fixed<>::from(price, 2)->raw(), 12345u);
}
