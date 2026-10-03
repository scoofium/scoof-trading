#include <gtest/gtest.h>

#include <string>

#include "common/DecimalText.h"
#include "common/Hmac.h"
#include "common/JsonText.h"

namespace {
    using scoof::protocol::parse_decimal;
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

TEST(JsonTextTest, EscapesWhatJsonRequires) {
    std::string out;
    scoof::protocol::append_json_string(out, "a\"b\\c\n\x01");
    EXPECT_EQ(out, R"("a\"b\\c\n\u0001")");
}

TEST(HmacTest, MatchesRfc4231) {
    // RFC 4231, test case 2.
    EXPECT_EQ(scoof::protocol::hmac_sha256_hex("Jefe", "what do ya want for nothing?"),
              "5bdcc146bf60754e6a042426089575c75a003f089d2739839dec58b964ec3843");
}
