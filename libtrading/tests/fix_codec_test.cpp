#include <gtest/gtest.h>

#include <array>
#include <chrono>
#include <cstdint>
#include <limits>
#include <string>
#include <string_view>

#include "fix/Integer.h"
#include "fix/Timestamp.h"
#include "fix/Wire.h"

using namespace scoof;
using namespace std::chrono_literals;

static_assert(fix::count_digits(0) == 1);
static_assert(fix::count_digits(9) == 1);
static_assert(fix::count_digits(10) == 2);
static_assert(fix::count_digits(std::numeric_limits<std::uint64_t>::max()) == 20);
static_assert(fix::parse_int<int>("-42") == -42);
static_assert(!fix::parse_int<unsigned>("-42").has_value());

TEST(FixWire, FindsSohAtEveryPosition) {
    for (std::size_t length = 0; length <= 40; ++length) {
        for (std::size_t position = 0; position < length; ++position) {
            std::string text(length, 'x');
            text[position] = fix::SOH;
            // A later SOH must not win over the first one.
            if (position + 3 < length) {
                text[position + 3] = fix::SOH;
            }

            EXPECT_EQ(fix::find_soh(text.data(), text.data() + text.size()), text.data() + position);
        }

        const std::string without(length, '\x02');
        EXPECT_EQ(fix::find_soh(without.data(), without.data() + without.size()), without.data() + without.size());
    }
}

TEST(FixWire, ChecksumIsTheByteSumModulo256) {
    const std::string_view body = "8=FIX.4.2\x01" "9=65\x01" "35=A\x01" "49=SERVER\x01" "56=CLIENT\x01" "34=177\x01"
                                  "52=20090107-18:15:16\x01" "98=0\x01" "108=30\x01";
    EXPECT_EQ(fix::checksum(body.data(), body.data() + body.size()), 62u);

    const std::string high(1000, '\xFF');
    EXPECT_EQ(fix::checksum(high.data(), high.data() + high.size()), (1000u * 255u) % 256u);
    EXPECT_EQ(fix::checksum(high.data(), high.data()), 0u);
}

TEST(FixInteger, WritesPaddedDigits) {
    std::array<char, 32> buffer{};
    const auto padded = [&](const std::uint64_t value, const std::uint32_t digits) {
        return std::string(buffer.data(), fix::write_padded(buffer.data(), value, digits));
    };

    EXPECT_EQ(padded(7, 3), "007");
    EXPECT_EQ(padded(62, 3), "062");
    EXPECT_EQ(padded(255, 3), "255");
    EXPECT_EQ(padded(5, 1), "5");
    EXPECT_EQ(padded(0, 4), "0000");
    // Only the low digits are kept.
    EXPECT_EQ(padded(12345, 2), "45");
}

TEST(FixInteger, ParsesSignedValues) {
    const auto as_int = [](const std::string_view text) {
        return fix::parse_int<std::int64_t>(text);
    };

    EXPECT_EQ(as_int("0"), 0);
    EXPECT_EQ(as_int("-17"), -17);
    EXPECT_EQ(as_int("007"), 7);
    EXPECT_EQ(as_int("9223372036854775807"), std::numeric_limits<std::int64_t>::max());
    EXPECT_EQ(as_int("-9223372036854775808"), std::numeric_limits<std::int64_t>::min());
    EXPECT_FALSE(as_int("9223372036854775808").has_value());
    EXPECT_FALSE(as_int("-9223372036854775809").has_value());
    EXPECT_FALSE(as_int("").has_value());
    EXPECT_FALSE(as_int("-").has_value());
    EXPECT_FALSE(as_int("+1").has_value());
    EXPECT_FALSE(as_int("1.0").has_value());
    EXPECT_FALSE(as_int(" 1").has_value());
}

TEST(FixInteger, ParsesWithinTheTargetRange) {
    EXPECT_EQ(fix::parse_int<std::uint64_t>("18446744073709551615"), std::numeric_limits<std::uint64_t>::max());
    EXPECT_FALSE(fix::parse_int<std::uint64_t>("18446744073709551616").has_value());
    EXPECT_FALSE(fix::parse_int<std::uint64_t>("-1").has_value());
    EXPECT_EQ(fix::parse_int<std::uint8_t>("255"), 255);
    EXPECT_FALSE(fix::parse_int<std::uint8_t>("256").has_value());
    EXPECT_EQ(fix::parse_int<std::int8_t>("-128"), -128);
    EXPECT_FALSE(fix::parse_int<std::int8_t>("128").has_value());
}

TEST(FixTimestamp, ParsesEveryFractionLength) {
    using namespace std::chrono;
    const auto at = [](const std::string_view text) {
        return fix::parse_timestamp(text);
    };

    const sys_days day = 2009y / January / 7;
    EXPECT_EQ(at("20090107-18:15:16"), day + 18h + 15min + 16s);
    EXPECT_EQ(at("20090107-18:15:16.5"), day + 18h + 15min + 16s + 500ms);
    EXPECT_EQ(at("20090107-18:15:16.123"), day + 18h + 15min + 16s + 123ms);
    EXPECT_EQ(at("20090107-18:15:16.123456789"), day + 18h + 15min + 16s + 123456789ns);
    EXPECT_EQ(at("19700101-00:00:00"), sys_days{});
    EXPECT_EQ(at("20240229-23:59:59"), sys_days(2024y / February / 29) + 23h + 59min + 59s);
    // A leap second folds into the next minute.
    EXPECT_EQ(at("20161231-23:59:60"), sys_days(2017y / January / 1));
}

TEST(FixTimestamp, ParsesOnlyYearsNanosecondsCanHold) {
    using namespace std::chrono;
    EXPECT_EQ(fix::parse_timestamp("22620101-00:00:00"), sys_days(2262y / January / 1));
    EXPECT_EQ(fix::parse_timestamp("16780101-00:00:00"), sys_days(1678y / January / 1));
    EXPECT_FALSE(fix::parse_timestamp("99991231-23:59:59").has_value());
    EXPECT_FALSE(fix::parse_timestamp("16000101-00:00:00").has_value());
}

TEST(FixTimestamp, RejectsMalformedText) {
    for (const std::string_view text : {
             "20090107-18:15",
             "20090107 18:15:16",
             "20091307-18:15:16",
             "20230229-18:15:16",
             "20090107-24:00:00",
             "20090107-18:60:00",
             "20090107-18:15:61",
             "20090107-18:15:16.",
             "20090107-18:15:16.1234567890",
             "20090107-18:15:16,123",
             "20090107-18:15:16.12a",
         }) {
        EXPECT_FALSE(fix::parse_timestamp(text).has_value()) << text;
    }
}

TEST(FixTimestamp, WritesAndParsesBack) {
    using namespace std::chrono;
    const fix::Timestamp time = sys_days(2031y / July / 4) + 23h + 1min + 2s + 3004005ns;

    std::array<char, 32> buffer{};
    const char* const end = fix::write_timestamp(buffer.data(), time);
    ASSERT_NE(end, nullptr);
    const std::string_view text(buffer.data(), static_cast<std::size_t>(end - buffer.data()));
    EXPECT_EQ(text, "20310704-23:01:02.003004005");
    EXPECT_EQ(fix::parse_timestamp(text), time);
}
