#include <gtest/gtest.h>

#include <string>
#include <utility>

#include "protocol/bybit/enums/Category.h"
#include "protocol/okx/enums/BookDepth.h"
#include "protocol/okx/enums/InstType.h"

#include "protocol/common/DecimalText.h"
#include "protocol/details/Hmac.h"
#include "protocol/details/JsonText.h"
#include "protocol/details/JsonWriter.h"

namespace {
    using scoof::protocol::parse_decimal;
    using scoof::protocol::parse_decimal_rounded;
}

TEST(DecimalTextTest, PrecisionIsTheDigitsAfterThePoint) {
    const auto price = parse_decimal("16493.50");
    ASSERT_TRUE(price);
    EXPECT_EQ(price->raw(), 1649350);
    EXPECT_EQ(price->precision(), 2);

    const auto whole = parse_decimal("42");
    ASSERT_TRUE(whole);
    EXPECT_EQ(whole->raw(), 42);
    EXPECT_EQ(whole->precision(), 0);

    const auto negative = parse_decimal("-0.000125");
    ASSERT_TRUE(negative);
    EXPECT_EQ(negative->raw(), -125);
    EXPECT_EQ(negative->precision(), 6);
}

TEST(DecimalTextTest, RejectsWhatIsNotADecimal) {
    EXPECT_FALSE(parse_decimal(""));
    EXPECT_FALSE(parse_decimal("abc"));
    EXPECT_FALSE(parse_decimal("1e5"));
    EXPECT_FALSE(parse_decimal("1.2.3"));
    EXPECT_FALSE(parse_decimal("99999999999999999999")); // beyond 64 bits
}

TEST(DecimalTextTest, RoundedKeepsWhatFitsExactly) {
    const auto exact = parse_decimal_rounded("16493.50");
    ASSERT_TRUE(exact);
    EXPECT_EQ(exact->raw(), 1649350);
    EXPECT_EQ(exact->precision(), 2);
}

TEST(DecimalTextTest, RoundedDropsTheDigitsThatDoNotFit) {
    // OKX's totalEq: 20 significant digits, 18 kept.
    const auto equity = parse_decimal_rounded("91884.8502560037982063");
    ASSERT_TRUE(equity);
    EXPECT_EQ(equity->raw(), 918848502560037982);
    EXPECT_EQ(equity->precision(), 13);

    // Half away from zero, either sign.
    const auto up = parse_decimal_rounded("1.23456789012345678951");
    ASSERT_TRUE(up);
    EXPECT_EQ(up->raw(), 123456789012345679);
    EXPECT_EQ(up->precision(), 17);
    const auto down = parse_decimal_rounded("-1.23456789012345678951");
    ASSERT_TRUE(down);
    EXPECT_EQ(down->raw(), -123456789012345679);

    // Leading zeros do not count: these fit exactly, 18 significant digits and 19 below 2^63.
    const auto small = parse_decimal_rounded("0.0000311811092368123456");
    ASSERT_TRUE(small);
    EXPECT_EQ(small->precision(), 22);
    EXPECT_EQ(small->raw(), 311811092368123456);
    const auto nineteen = parse_decimal_rounded("0.00003118110923681234567");
    ASSERT_TRUE(nineteen);
    EXPECT_EQ(nineteen->precision(), 23);
    EXPECT_EQ(nineteen->raw(), 3118110923681234567);

    // 19 significant digits above 2^63 lose the last.
    const auto large = parse_decimal_rounded("0.00009318110923681234567");
    ASSERT_TRUE(large);
    EXPECT_EQ(large->precision(), 22);
    EXPECT_EQ(large->raw(), 931811092368123457);
}

TEST(DecimalTextTest, RoundedRejectsWhatIsNotADecimal) {
    EXPECT_FALSE(parse_decimal_rounded(""));
    EXPECT_FALSE(parse_decimal_rounded("abc"));
    EXPECT_FALSE(parse_decimal_rounded("1.2.3456789012345678901"));
    EXPECT_FALSE(parse_decimal_rounded("1234567890123456789.5")); // 19 integer digits
    EXPECT_FALSE(parse_decimal_rounded("99999999999999999999")); // no point: not rounded
}

TEST(JsonTextTest, EscapesWhatJsonRequires) {
    std::string out;
    scoof::protocol::details::append_json_string(out, "a\"b\\c\n\x01");
    EXPECT_EQ(out, R"("a\"b\\c\n\u0001")");
}

TEST(HmacTest, MatchesRfc4231) {
    // RFC 4231, test case 2.
    EXPECT_EQ(scoof::protocol::details::hmac_sha256_hex("Jefe", "what do ya want for nothing?"),
              "5bdcc146bf60754e6a042426089575c75a003f089d2739839dec58b964ec3843");
    EXPECT_EQ(scoof::protocol::details::hmac_sha256_base64("Jefe", "what do ya want for nothing?"),
              "W9zBRr9gdU5qBCQmCJV1x1oAPwidJzmDnexYuWTsOEM=");
}

TEST(JsonWriterTest, PlacesCommasAndEscapes) {
    scoof::protocol::details::JsonWriter json;
    json.begin_object()
        .member("op", "sub\"scribe")
        .member_unless_empty("id", "")
        .key("args").begin_array().string("a").number(-42).begin_object().end_object().begin_array().end_array().end_array()
        .key("n").number(7)
        .end_object();
    EXPECT_EQ(std::move(json).take(), R"({"op":"sub\"scribe","args":["a",-42,{},[]],"n":7})");
}

TEST(NamedEnumTest, ToStringIsTheExchangesName) {
    EXPECT_EQ(to_string(scoof::bybit::Category::Linear), "linear");
    EXPECT_EQ(to_string(scoof::okx::InstType::Swap), "SWAP");
    EXPECT_EQ(to_string(scoof::okx::BookDepth::Bbo), "bbo-tbt");
    EXPECT_EQ(scoof::protocol::parse<scoof::okx::BookDepth>("books5"), scoof::okx::BookDepth::Books5);
}
