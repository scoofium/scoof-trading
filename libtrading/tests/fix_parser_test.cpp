#include <gtest/gtest.h>

#include <chrono>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "fix/MessageView.h"
#include "fix/MsgTypes.h"
#include "fix/Parser.h"
#include "fix/Tags.h"
#include "fix_test_utils.h"

using namespace scoof;
using namespace std::chrono_literals;
using fix_test::frame;
using fix_test::LOGON;
using fix_test::soh;

namespace {
    const std::string ORDER = frame(
        "35=D|49=CLIENT|56=BROKER|34=12|52=20240315-09:30:00.123|11=ORD-1|55=BTCUSDT|54=1|38=0.5|40=2|44=67123.45|59=0|60=20240315-09:30:00.123456|"
    );

    // The view points into the input, so parsing a temporary would leave it dangling.
    template<std::size_t N>
    fix::ParseResult parse(const std::string& input, fix::MessageView<N>& message, const fix::ParseOptions options = {}) {
        return fix::Parser(options).parse(input, message);
    }

    template<std::size_t N>
    fix::ParseResult parse(const std::string&& input, fix::MessageView<N>& message, fix::ParseOptions options = {}) = delete;

    // For inputs that are only checked for their status.
    fix::ParseStatus status_of(const std::string& input) {
        fix::MessageView<> message;
        return parse(input, message).status;
    }
}

TEST(FixParser, ParsesKnownLogon) {
    fix::MessageView<> message;
    const fix::ParseResult result = parse(LOGON, message);

    ASSERT_EQ(result.status, fix::ParseStatus::Ok);
    EXPECT_TRUE(result.ok());
    EXPECT_EQ(result.consumed, LOGON.size());
    EXPECT_EQ(message.raw(), LOGON);
    EXPECT_EQ(message.begin_string(), "FIX.4.2");
    EXPECT_EQ(message.body_length(), 65u);
    EXPECT_EQ(message.msg_type(), fix::msg_type::Logon);
    EXPECT_EQ(message.checksum(), 62u);

    const std::pair<fix::Tag, std::string_view> expected[] = {
        {8, "FIX.4.2"}, {9, "65"}, {35, "A"}, {49, "SERVER"}, {56, "CLIENT"}, {34, "177"},
        {52, "20090107-18:15:16"}, {98, "0"}, {108, "30"}, {10, "062"},
    };

    ASSERT_EQ(message.size(), std::size(expected));
    for (std::size_t i = 0; i < std::size(expected); ++i) {
        EXPECT_EQ(message[i].tag, expected[i].first) << "field " << i;
        EXPECT_EQ(message[i].value(), expected[i].second) << "field " << i;
    }
}

TEST(FixParser, IteratesFieldsInWireOrder) {
    fix::MessageView<> message;
    ASSERT_TRUE(parse(LOGON, message).ok());

    std::string rebuilt;
    for (const fix::Field& field : message) {
        rebuilt += std::to_string(field.tag) + "=" + std::string(field.value()) + fix::SOH;
    }

    EXPECT_EQ(rebuilt, LOGON);
}

TEST(FixParser, ValuesPointIntoTheInput) {
    fix::MessageView<> message;
    ASSERT_TRUE(parse(LOGON, message).ok());

    const std::string_view sender = *message.get(fix::tag::SenderCompID);
    EXPECT_GE(sender.data(), LOGON.data());
    EXPECT_LT(sender.data(), LOGON.data() + LOGON.size());
}

TEST(FixParser, TypedGetters) {
    fix::MessageView<> message;
    ASSERT_TRUE(parse(ORDER, message).ok());

    EXPECT_EQ(message.get(fix::tag::Symbol), "BTCUSDT");
    EXPECT_EQ(message.get_int(fix::tag::MsgSeqNum), 12);
    EXPECT_EQ(message.get_int<std::uint32_t>(fix::tag::MsgSeqNum), 12u);
    EXPECT_EQ(message.get_char(fix::tag::Side), '1');
    EXPECT_EQ(message.get_decimal(fix::tag::Price, 2)->raw(), 6712345u);
    EXPECT_EQ(message.get_decimal(fix::tag::OrderQty, 8)->raw(), 50000000u);

    using namespace std::chrono;
    const sys_days day = 2024y / March / 15;
    EXPECT_EQ(message.get_timestamp(fix::tag::SendingTime), day + 9h + 30min + 123ms);
    EXPECT_EQ(message.get_timestamp(fix::tag::TransactTime), day + 9h + 30min + 123456us);

    // A present field of the wrong shape and an absent field both give nothing.
    EXPECT_FALSE(message.get_int(fix::tag::Symbol).has_value());
    EXPECT_FALSE(message.get_char(fix::tag::Symbol).has_value());
    EXPECT_FALSE(message.get_bool(fix::tag::Side).has_value());
    EXPECT_FALSE(message.get(fix::tag::Account).has_value());
    EXPECT_FALSE(message.get_int(fix::tag::Account).has_value());
    EXPECT_FALSE(message.get_timestamp(fix::tag::Account).has_value());
    EXPECT_FALSE(message.contains(fix::tag::Account));
    EXPECT_TRUE(message.contains(fix::tag::ClOrdID));
}

TEST(FixParser, ParsesBooleans) {
    const std::string input = frame("35=4|43=Y|123=N|141=X|");
    fix::MessageView<> message;
    ASSERT_TRUE(parse(input, message).ok());
    EXPECT_EQ(message.get_bool(fix::tag::PossDupFlag), true);
    EXPECT_EQ(message.get_bool(fix::tag::GapFillFlag), false);
    EXPECT_FALSE(message.get_bool(fix::tag::ResetSeqNumFlag).has_value());
}

TEST(FixParser, WalksRepeatingGroups) {
    const std::string snapshot = frame("35=W|55=ETHUSDT|268=3|269=0|270=3000.5|271=2|269=1|270=3001|271=1.25|269=0|270=2999.75|271=4|");
    fix::MessageView<> message;
    ASSERT_TRUE(parse(snapshot, message).ok());
    ASSERT_EQ(message.get_int(fix::tag::NoMDEntries), 3);

    std::string prices;
    int entries = 0;
    std::size_t index = message.find_index(fix::tag::MDEntryType);
    while (index != fix::MessageView<>::npos) {
        ++entries;
        const std::size_t price = message.find_index(fix::tag::MDEntryPx, index);
        ASSERT_NE(price, fix::MessageView<>::npos);
        prices += std::string(message[price].value()) + ";";
        index = message.find_index(fix::tag::MDEntryType, index + 1);
    }

    EXPECT_EQ(entries, 3);
    EXPECT_EQ(prices, "3000.5;3001;2999.75;");
}

TEST(FixParser, ParsesBackToBackMessages) {
    const std::string stream = LOGON + ORDER + LOGON;
    std::string_view rest = stream;
    const fix::Parser parser;
    fix::MessageView<> message;

    for (const std::string_view type : {"A", "D", "A"}) {
        const fix::ParseResult result = parser.parse(rest, message);
        ASSERT_TRUE(result.ok());
        EXPECT_EQ(message.msg_type(), type);
        rest.remove_prefix(result.consumed);
    }

    EXPECT_TRUE(rest.empty());
    EXPECT_EQ(parser.parse(rest, message).status, fix::ParseStatus::Incomplete);
}

TEST(FixParser, EveryProperPrefixIsIncomplete) {
    const fix::Parser parser;
    fix::MessageView<> message;
    for (const std::string& full : {LOGON, ORDER}) {
        for (std::size_t length = 0; length < full.size(); ++length) {
            const fix::ParseResult result = parser.parse(std::string_view(full).substr(0, length), message);
            EXPECT_EQ(result.status, fix::ParseStatus::Incomplete) << "prefix of " << length << " bytes";
            EXPECT_EQ(result.consumed, 0u);
        }
    }
}

TEST(FixParser, AcceptsFixtBeginString) {
    const std::string input = frame("35=0|", "FIXT.1.1");
    fix::MessageView<> message;
    ASSERT_TRUE(parse(input, message).ok());
    EXPECT_EQ(message.begin_string(), "FIXT.1.1");
    EXPECT_EQ(message.msg_type(), fix::msg_type::Heartbeat);
}

TEST(FixParser, AcceptsMultiCharacterMsgType) {
    const std::string input = frame("35=AE|571=R1|");
    fix::MessageView<> message;
    ASSERT_TRUE(parse(input, message).ok());
    EXPECT_EQ(message.msg_type(), "AE");
}

TEST(FixParser, RejectsBadBeginString) {
    EXPECT_EQ(status_of("X"), fix::ParseStatus::BadBeginString);
    EXPECT_EQ(status_of("9=5|"), fix::ParseStatus::BadBeginString);
    EXPECT_EQ(status_of("8X"), fix::ParseStatus::BadBeginString);
    EXPECT_EQ(status_of(soh("8=|9=5|35=0|10=000|")), fix::ParseStatus::BadBeginString);
    // Too long to be a BeginString, even though no SOH has arrived yet.
    EXPECT_EQ(status_of("8=" + std::string(40, 'F')), fix::ParseStatus::BadBeginString);
}

TEST(FixParser, RejectsBadBodyLength) {
    EXPECT_EQ(status_of(soh("8=FIX.4.4|X=5|")), fix::ParseStatus::BadBodyLength);
    EXPECT_EQ(status_of(soh("8=FIX.4.4|9=|35=0|10=000|")), fix::ParseStatus::BadBodyLength);
    EXPECT_EQ(status_of(soh("8=FIX.4.4|9=5a|35=0|10=000|")), fix::ParseStatus::BadBodyLength);
    EXPECT_EQ(status_of(soh("8=FIX.4.4|9=-5|35=0|10=000|")), fix::ParseStatus::BadBodyLength);
    EXPECT_EQ(status_of(soh("8=FIX.4.4|9=1234567890|")), fix::ParseStatus::BadBodyLength);

    // A length that does not land on the trailer, one byte short and one byte long.
    const std::string good = frame("35=0|49=A|");
    std::string shorter = good;
    shorter.replace(shorter.find("9=10"), 4, "9=9");
    EXPECT_EQ(status_of(shorter), fix::ParseStatus::BadBodyLength);
    std::string longer = good;
    longer.replace(longer.find("9=10"), 4, "9=11");
    EXPECT_EQ(status_of(longer + "XXXX"), fix::ParseStatus::BadBodyLength);
}

TEST(FixParser, RejectsBodyLongerThanTheLimit) {
    fix::MessageView<> message;
    EXPECT_EQ(parse(ORDER, message, {.max_body_length = 10}).status, fix::ParseStatus::BadBodyLength);
    EXPECT_TRUE(parse(ORDER, message, {.max_body_length = 10000}).ok());
}

TEST(FixParser, RejectsWrongChecksum) {
    std::string corrupted = LOGON;
    corrupted[corrupted.find("SERVER")] = 'T';

    fix::MessageView<> message;
    const fix::ParseResult result = parse(corrupted, message);
    EXPECT_EQ(result.status, fix::ParseStatus::BadChecksum);
    // The frame itself is sound, so the caller learns how much to skip.
    EXPECT_EQ(result.consumed, corrupted.size());

    const fix::ParseResult lenient = parse(corrupted, message, {.validate_checksum = false});
    ASSERT_TRUE(lenient.ok());
    EXPECT_EQ(message.get(fix::tag::SenderCompID), "TERVER");
}

TEST(FixParser, RejectsMalformedChecksumField) {
    const std::string without_trailer = LOGON.substr(0, LOGON.size() - fix::TRAILER_SIZE);
    EXPECT_EQ(status_of(without_trailer + soh("10=06A|")), fix::ParseStatus::BadChecksum);
    EXPECT_EQ(status_of(without_trailer + soh("10=999|")), fix::ParseStatus::BadChecksum);
    EXPECT_EQ(status_of(without_trailer + "10=062X"), fix::ParseStatus::BadChecksum);
}

TEST(FixParser, RequiresMsgTypeFirst) {
    EXPECT_EQ(status_of(frame("49=A|35=0|")), fix::ParseStatus::MissingMsgType);
    EXPECT_EQ(status_of(frame("")), fix::ParseStatus::MissingMsgType);
}

TEST(FixParser, RejectsBadTags) {
    EXPECT_EQ(status_of(frame("35=0|abc=1|")), fix::ParseStatus::BadTag);
    EXPECT_EQ(status_of(frame("35=0|=1|")), fix::ParseStatus::BadTag);
    EXPECT_EQ(status_of(frame("35=0|049=A|")), fix::ParseStatus::BadTag);
    EXPECT_EQ(status_of(frame("35=0|1234567890=A|")), fix::ParseStatus::BadTag);
    EXPECT_EQ(status_of(frame("35=0|49A|")), fix::ParseStatus::BadTag);
    EXPECT_EQ(status_of(frame("35=0|49|")), fix::ParseStatus::BadTag);
}

TEST(FixParser, RejectsEmptyValues) {
    EXPECT_EQ(status_of(frame("35=0|58=|")), fix::ParseStatus::EmptyValue);
    EXPECT_EQ(status_of(frame("35=|")), fix::ParseStatus::EmptyValue);
}

TEST(FixParser, ValuesMayContainEquals) {
    const std::string input = frame("35=0|58=a=b=c|");
    fix::MessageView<> message;
    ASSERT_TRUE(parse(input, message).ok());
    EXPECT_EQ(message.get(fix::tag::Text), "a=b=c");
}

TEST(FixParser, DataFieldsMayContainSoh) {
    const std::string raw = frame("35=A|95=7|96=a|b=c|d|98=0|");
    fix::MessageView<> message;
    ASSERT_TRUE(parse(raw, message).ok());
    EXPECT_EQ(message.get(fix::tag::RawData), soh("a|b=c|d"));
    EXPECT_EQ(message.get_int(fix::tag::EncryptMethod), 0);

    // The signature pair is the one where the data tag is not the length tag plus one.
    const std::string signed_input = frame("35=0|93=3|89=||||");
    ASSERT_TRUE(parse(signed_input, message).ok());
    EXPECT_EQ(message.get(fix::tag::Signature), soh("|||"));
}

TEST(FixParser, DataFieldOnlyFollowsItsLength) {
    // RawData without RawDataLength right before it is an ordinary SOH-terminated field.
    const std::string input = frame("35=A|95=7|98=0|96=abc|");
    fix::MessageView<> message;
    ASSERT_TRUE(parse(input, message).ok());
    EXPECT_EQ(message.get(fix::tag::RawData), "abc");
}

TEST(FixParser, RejectsBadDataLength) {
    EXPECT_EQ(status_of(frame("35=A|95=2|96=abc|")), fix::ParseStatus::BadDataLength);
    EXPECT_EQ(status_of(frame("35=A|95=9|96=abc|")), fix::ParseStatus::BadDataLength);
    EXPECT_EQ(status_of(frame("35=A|95=x|96=abc|")), fix::ParseStatus::BadDataLength);
    EXPECT_EQ(status_of(frame("35=A|95=0|96=abc|")), fix::ParseStatus::BadDataLength);
}

TEST(FixParser, RejectsMoreFieldsThanCapacity) {
    // 8, 9, 35 and 10 plus two body fields.
    const std::string six = frame("35=0|49=A|56=B|");
    fix::MessageView<6> fits;
    EXPECT_TRUE(parse(six, fits).ok());
    EXPECT_EQ(fits.size(), 6u);

    fix::MessageView<5> no_room_for_trailer;
    EXPECT_EQ(parse(six, no_room_for_trailer).status, fix::ParseStatus::TooManyFields);

    const std::string four = frame("35=0|");
    const std::string five = frame("35=0|49=A|");
    fix::MessageView<4> tight;
    EXPECT_TRUE(parse(four, tight).ok());
    EXPECT_EQ(parse(five, tight).status, fix::ParseStatus::TooManyFields);
}

TEST(FixParser, FindsSohAtEveryOffset) {
    // Values of every length around the eight byte scanning stride.
    const auto value_of_length = [](const int length) {
        return std::string(static_cast<std::size_t>(length), static_cast<char>('a' + length % 26));
    };

    std::string body = "35=0|";
    for (int length = 1; length <= 40; ++length) {
        body += std::to_string(1000 + length) + "=" + value_of_length(length) + "|";
    }

    const std::string input = frame(body);
    fix::MessageView<> message;
    ASSERT_TRUE(parse(input, message).ok());
    for (int length = 1; length <= 40; ++length) {
        EXPECT_EQ(message.get(static_cast<fix::Tag>(1000 + length)), value_of_length(length));
    }
}

TEST(FixParser, KeepsHighBitBytes) {
    // UTF-8 text must survive, and must not trip the SOH scan.
    const std::string text = "\xD0\x9F\xD1\x80\xD0\xB8\xD0\xB2\xD0\xB5\xD1\x82 \xE2\x82\xAC";
    const std::string input = frame("35=0|58=" + text + "|");
    fix::MessageView<> message;
    ASSERT_TRUE(parse(input, message).ok());
    EXPECT_EQ(message.get(fix::tag::Text), text);
}

TEST(FixParser, StatusNames) {
    EXPECT_EQ(fix::to_string(fix::ParseStatus::Ok), "Ok");
    EXPECT_EQ(fix::to_string(fix::ParseStatus::BadChecksum), "BadChecksum");
}
