#include <gtest/gtest.h>

#include <limits>
#include <format>
#include <optional>
#include <random>
#include <string>
#include <string_view>
#include <system_error>

#include "tools/decimal/Fixed.h"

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

TEST(Fixed, FromFpRoundsTheScaledValueNotTheSum) {
    // 0.49999999999999994 + 0.5 is exactly 1.0 in double; the value itself is below half.
    EXPECT_EQ(scoof::Fixed<0>::from(0.49999999999999994)->raw(), 0u);
    // From 2^52 up doubles are integers, and adding 0.5 rounded odd ones up by one.
    EXPECT_EQ(scoof::Fixed<0>::from(4503599627370497.0)->raw(), 4503599627370497u);
    EXPECT_EQ(scoof::Fixed<0>::from(4503599627370495.5)->raw(), 4503599627370496u);
    EXPECT_EQ(scoof::Fixed<2>::from(2.5)->raw(), 250u);
    // The largest double below 2^64, and 2^64 itself.
    EXPECT_EQ(scoof::Fixed<0>::from(18446744073709549568.0)->raw(), 18446744073709549568u);
    EXPECT_FALSE(scoof::Fixed<0>::from(18446744073709551616.0).has_value());
}

TEST(Fixed, StaticPrecisionNeedsNoPrecisionArgument) {
    constexpr scoof::Fixed<4> price(123);
    EXPECT_EQ(price.raw(), 123u);
    EXPECT_EQ(price.precision(), 4);
}

#ifndef NDEBUG
TEST(FixedDeathTest, StaticPrecisionRejectsAnotherPrecision) {
    EXPECT_DEATH((void)scoof::Fixed<4>(123, 2), "another precision");
}
#endif

// The reference takes 128-bit integers, which MSVC has none of.
#ifdef __SIZEOF_INT128__
namespace {
    // A plain reference for from(string): digit by digit, in 128 bits, with a sticky overflow.
    std::optional<std::uint64_t> reference_parse(const std::string_view text, const unsigned precision) {
        if (precision == scoof::DYNAMIC_PRECISION) {
            return std::nullopt;
        }
        __extension__ using Wide = unsigned __int128;
        constexpr Wide limit = std::numeric_limits<std::uint64_t>::max();
        Wide value = 0;
        bool overflow = false;
        const auto push = [&](const unsigned digit) {
            value = value * 10 + digit;
            if (value > limit) {
                overflow = true;
                value = limit + 1; // stays above the limit
            }
        };
        const auto is_digit = [](const char c) { return c >= '0' && c <= '9'; };

        std::size_t i = 0;
        for (; i < text.size() && is_digit(text[i]); ++i) {
            push(static_cast<unsigned>(text[i] - '0'));
        }
        if (i == 0) {
            return std::nullopt;
        }
        unsigned kept = 0;
        bool round_up = false;
        if (i < text.size()) {
            if (text[i] != '.' || i + 1 == text.size() || !is_digit(text[i + 1])) {
                return std::nullopt;
            }
            for (++i; i < text.size(); ++i) {
                if (!is_digit(text[i])) {
                    return std::nullopt;
                }
                if (kept < precision) {
                    push(static_cast<unsigned>(text[i] - '0'));
                    ++kept;
                } else if (kept == precision) {
                    round_up = text[i] >= '5';
                    ++kept; // only the first dropped digit counts
                }
            }
        }
        for (; kept < precision; ++kept) {
            push(0);
        }
        if (round_up) {
            value += 1;
        }
        if (overflow || value > limit) {
            return std::nullopt;
        }
        return static_cast<std::uint64_t>(value);
    }
}

TEST(Fixed, FromStringMatchesAReferenceOnRandomInput) {
    // Every length around the 8-character steps of the fast path and the 19 digits that always
    // fit, with stray characters anywhere, parsed from views into a larger buffer so that
    // nothing past the view is used.
    std::mt19937_64 rng(42);
    const auto pick = [&](const std::size_t n) { return static_cast<std::size_t>(rng() % n); };
    constexpr std::string_view digits = "0123456789";
    constexpr std::string_view others(".-+ e/:x\0\xff", 10); // with the NUL
    int parsed = 0;
    for (int round = 0; round < 200'000; ++round) {
        std::string text;
        const std::size_t int_digits = pick(26);
        for (std::size_t i = 0; i < int_digits; ++i) {
            text += digits[pick(round % 3 == 0 ? 2 : 10)]; // some runs of mostly zeros
        }
        if (pick(4) != 0) {
            text += '.';
            const std::size_t frac_digits = pick(26);
            for (std::size_t i = 0; i < frac_digits; ++i) {
                text += digits[pick(10)];
            }
        }
        if (!text.empty() && pick(5) == 0) {
            text[pick(text.size())] = others[pick(others.size())];
        }
        const auto precision = static_cast<std::uint8_t>(pick(5) == 0 ? pick(256) : pick(21));

        // Digits on both sides of the view, which a parse reading past it would pick up.
        const std::string buffer = "12345678" + text + "87654321";
        const std::string_view view(buffer.data() + 8, text.size());

        const auto expected = reference_parse(view, precision);
        const auto actual = scoof::Fixed<>::from(view, precision);
        ASSERT_EQ(actual.has_value(), expected.has_value()) << '"' << text << "\" at precision " << int{precision};
        if (expected) {
            ASSERT_EQ(actual->raw(), *expected) << '"' << text << "\" at precision " << int{precision};
            ASSERT_EQ(actual->precision(), precision);
            ++parsed;
        }
    }
    // About a quarter parse (most others overflow), so the comparison is not just of rejections.
    EXPECT_GT(parsed, 40'000);
}
#endif

namespace {
    template<std::uint8_t P, scoof::FixedRep Raw, typename Tag>
    std::string text(const scoof::Fixed<P, Raw, Tag> value) {
        char buffer[scoof::FIXED_CHARS_MAX];
        const auto result = scoof::to_chars(buffer, buffer + sizeof(buffer), value);
        EXPECT_EQ(result.ec, std::errc{});
        return std::string(buffer, result.ptr);
    }
}

TEST(FixedText, WritesAllFractionDigits) {
    EXPECT_EQ(text(scoof::Fixed<2>(12345)), "123.45");
    EXPECT_EQ(text(scoof::Fixed<2>(150)), "1.50");
    EXPECT_EQ(text(scoof::Fixed<2>(5)), "0.05");
    EXPECT_EQ(text(scoof::Fixed<2>(12)), "0.12");
    EXPECT_EQ(text(scoof::Fixed<2>(0)), "0.00");
    EXPECT_EQ(text(scoof::Fixed<0>(7)), "7");
    EXPECT_EQ(text(scoof::Fixed<0>(0)), "0");
}

TEST(FixedText, WritesSign) {
    EXPECT_EQ(text(scoof::SignedFixed<2>(-12345)), "-123.45");
    EXPECT_EQ(text(scoof::SignedFixed<2>(-5)), "-0.05");
    EXPECT_EQ(text(scoof::SignedFixed<0>(std::numeric_limits<std::int64_t>::min())), "-9223372036854775808");
}

TEST(FixedText, WritesExtremes) {
    EXPECT_EQ(text(scoof::Fixed<19>(std::numeric_limits<std::uint64_t>::max())), "1.8446744073709551615");
    const std::string tiny = text(scoof::SignedFixed<>(-1, 254));
    EXPECT_EQ(tiny.size(), scoof::FIXED_CHARS_MAX);
    EXPECT_EQ(tiny, "-0." + std::string(253, '0') + "1");
}

TEST(FixedText, RejectsShortBuffer) {
    char buffer[4];
    const auto result = scoof::to_chars(buffer, buffer + sizeof(buffer), scoof::Fixed<2>(12345));
    EXPECT_EQ(result.ec, std::errc::value_too_large);
    EXPECT_EQ(result.ptr, buffer + sizeof(buffer));
}

TEST(FixedText, Formats) {
    EXPECT_EQ(std::format("{}", scoof::Fixed<4>(15000)), "1.5000");
    EXPECT_EQ(std::format("[{:<7}]", scoof::Fixed<>(995, 2)), "[9.95   ]");
}

// to_chars is usable in constant expressions.
static_assert([] {
    char buffer[8];
    const auto result = scoof::to_chars(buffer, buffer + sizeof(buffer), scoof::Fixed<2>(995));
    return std::string_view(buffer, result.ptr) == "9.95";
}());
