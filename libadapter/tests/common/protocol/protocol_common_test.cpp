#include <gtest/gtest.h>

#include <string>
#include <utility>

#include "adapter/bybit/protocol/enums/Category.h"
#include "adapter/okx/protocol/enums/BookDepth.h"
#include "adapter/okx/protocol/enums/InstType.h"

#include "adapter/common/protocol/details/Hmac.h"
#include "adapter/common/protocol/details/JsonText.h"
#include "adapter/common/protocol/details/JsonWriter.h"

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
