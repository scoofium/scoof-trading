#include <gtest/gtest.h>

#include <chrono>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <string>
#include <string_view>

#include "fix/FixParser.h"

using namespace scoof;
using namespace std::chrono_literals;

namespace {
    // Tests spell SOH as '|' for readability.
    std::string soh(std::string text) {
        for (char& c : text) {
            if (c == '|') {
                c = fix::SOH;
            }
        }

        return text;
    }

    std::uint8_t sum_of(const std::string_view text) {
        unsigned sum = 0;
        for (const char c : text) {
            sum += static_cast<unsigned char>(c);
        }

        return static_cast<std::uint8_t>(sum % 256);
    }

    // Wraps a body (with '|' separators) in a correct header and trailer.
    std::string frame(const std::string_view body_with_pipes, const std::string_view begin_string = "FIX.4.4") {
        const std::string body = soh(std::string(body_with_pipes));
        std::string message = "8=" + std::string(begin_string) + '\x01' + "9=" + std::to_string(body.size()) + '\x01' + body;
        char checksum[4];
        std::snprintf(checksum, sizeof(checksum), "%03u", static_cast<unsigned>(sum_of(message)));
        return message + "10=" + checksum + '\x01';
    }

    // The view points into the input, so parsing a temporary would leave it dangling.
    fix::ParseResult parse(const std::string& input, fix::MessageView<>& message, const fix::ParseOptions& options = {}) {
        return fix::parse(std::string_view(input), message, options);
    }

    fix::ParseResult parse(const std::string&& input, fix::MessageView<>& message, const fix::ParseOptions& options = {}) = delete;

    // For inputs that are only checked for their status.
    fix::ParseStatus status_of(const std::string& input) {
        fix::MessageView<> message;
        return fix::parse(std::string_view(input), message).status;
    }

    // The classic Logon example; body length and checksum were computed independently.
    const std::string LOGON = soh("8=FIX.4.2|9=65|35=A|49=SERVER|56=CLIENT|34=177|52=20090107-18:15:16|98=0|108=30|10=062|");

    const std::string ORDER = frame(
        "35=D|49=CLIENT|56=BROKER|34=12|52=20240315-09:30:00.123|11=ORD-1|55=BTCUSDT|54=1|38=0.5|40=2|44=67123.45|59=0|60=20240315-09:30:00.123456|"
    );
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

    ASSERT_EQ(message.size(), 10u);
    const std::pair<fix::Tag, std::string_view> expected[] = {
        {8, "FIX.4.2"}, {9, "65"}, {35, "A"}, {49, "SERVER"}, {56, "CLIENT"}, {34, "177"},
        {52, "20090107-18:15:16"}, {98, "0"}, {108, "30"}, {10, "062"},
    };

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
    fix::MessageView<> message;
    const std::string input = frame("35=4|43=Y|123=N|141=X|");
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
    std::size_t index = message.find_index(fix::tag::MDEntryType);
    int entries = 0;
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
    fix::MessageView<> message;

    const std::string_view types[] = {"A", "D", "A"};
    for (const std::string_view type : types) {
        const fix::ParseResult result = fix::parse(rest, message);
        ASSERT_TRUE(result.ok());
        EXPECT_EQ(message.msg_type(), type);
        rest.remove_prefix(result.consumed);
    }

    EXPECT_TRUE(rest.empty());
    EXPECT_EQ(fix::parse(rest, message).status, fix::ParseStatus::Incomplete);
}

TEST(FixParser, EveryProperPrefixIsIncomplete) {
    fix::MessageView<> message;
    for (const std::string& full : {LOGON, ORDER}) {
        for (std::size_t length = 0; length < full.size(); ++length) {
            const fix::ParseResult result = fix::parse(std::string_view(full).substr(0, length), message);
            EXPECT_EQ(result.status, fix::ParseStatus::Incomplete) << "prefix of " << length << " bytes";
            EXPECT_EQ(result.consumed, 0u);
        }
    }
}

TEST(FixParser, AcceptsFixtBeginString) {
    fix::MessageView<> message;
    const std::string input = frame("35=0|", "FIXT.1.1");
    ASSERT_TRUE(parse(input, message).ok());
    EXPECT_EQ(message.begin_string(), "FIXT.1.1");
    EXPECT_EQ(message.msg_type(), fix::msg_type::Heartbeat);
}

TEST(FixParser, AcceptsMultiCharacterMsgType) {
    fix::MessageView<> message;
    const std::string input = frame("35=AE|571=R1|");
    ASSERT_TRUE(parse(input, message).ok());
    EXPECT_EQ(message.msg_type(), "AE");
}

TEST(FixParser, RejectsBadBeginString) {
    fix::MessageView<> message;
    EXPECT_EQ(status_of("X"), fix::ParseStatus::BadBeginString);
    EXPECT_EQ(status_of("9=5|"), fix::ParseStatus::BadBeginString);
    EXPECT_EQ(status_of("8X"), fix::ParseStatus::BadBeginString);
    EXPECT_EQ(status_of(soh("8=|9=5|35=0|10=000|")), fix::ParseStatus::BadBeginString);
    // Too long to be a BeginString, even though no SOH has arrived yet.
    EXPECT_EQ(status_of("8=" + std::string(40, 'F')), fix::ParseStatus::BadBeginString);
}

TEST(FixParser, RejectsBadBodyLength) {
    fix::MessageView<> message;
    EXPECT_EQ(status_of(soh("8=FIX.4.4|X=5|")), fix::ParseStatus::BadBodyLength);
    EXPECT_EQ(status_of(soh("8=FIX.4.4|9=|35=0|10=000|")), fix::ParseStatus::BadBodyLength);
    EXPECT_EQ(status_of(soh("8=FIX.4.4|9=5a|35=0|10=000|")), fix::ParseStatus::BadBodyLength);
    EXPECT_EQ(status_of(soh("8=FIX.4.4|9=1234567890|")), fix::ParseStatus::BadBodyLength);

    // A length that does not land on the trailer, one byte short and one byte long.
    std::string good = frame("35=0|49=A|");
    std::string shorter = good;
    shorter.replace(shorter.find("9=10"), 4, "9=9");
    EXPECT_EQ(status_of(shorter), fix::ParseStatus::BadBodyLength);
    std::string longer = good;
    longer.replace(longer.find("9=10"), 4, "9=11");
    EXPECT_EQ(status_of(longer + "XXXX"), fix::ParseStatus::BadBodyLength);
}

TEST(FixParser, RejectsBodyLongerThanTheLimit) {
    fix::MessageView<> message;
    const std::string order = ORDER;
    EXPECT_EQ(parse(order, message, {.validate_checksum = true, .max_body_length = 10}).status, fix::ParseStatus::BadBodyLength);
    EXPECT_TRUE(parse(order, message, {.validate_checksum = true, .max_body_length = 10000}).ok());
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
    fix::MessageView<> message;
    const std::string body = soh("8=FIX.4.2|9=65|35=A|49=SERVER|56=CLIENT|34=177|52=20090107-18:15:16|98=0|108=30|");
    EXPECT_EQ(status_of(body + soh("10=06A|")), fix::ParseStatus::BadChecksum);
    EXPECT_EQ(status_of(body + soh("10=999|")), fix::ParseStatus::BadChecksum);
    EXPECT_EQ(status_of(body + "10=062X"), fix::ParseStatus::BadChecksum);
}

TEST(FixParser, RequiresMsgTypeFirst) {
    fix::MessageView<> message;
    EXPECT_EQ(status_of(frame("49=A|35=0|")), fix::ParseStatus::MissingMsgType);
    EXPECT_EQ(status_of(frame("")), fix::ParseStatus::MissingMsgType);
}

TEST(FixParser, RejectsBadTags) {
    fix::MessageView<> message;
    EXPECT_EQ(status_of(frame("35=0|abc=1|")), fix::ParseStatus::BadTag);
    EXPECT_EQ(status_of(frame("35=0|=1|")), fix::ParseStatus::BadTag);
    EXPECT_EQ(status_of(frame("35=0|049=A|")), fix::ParseStatus::BadTag);
    EXPECT_EQ(status_of(frame("35=0|1234567890=A|")), fix::ParseStatus::BadTag);
    EXPECT_EQ(status_of(frame("35=0|49A|")), fix::ParseStatus::BadTag);
    EXPECT_EQ(status_of(frame("35=0|49|")), fix::ParseStatus::BadTag);
}

TEST(FixParser, RejectsEmptyValues) {
    fix::MessageView<> message;
    EXPECT_EQ(status_of(frame("35=0|58=|")), fix::ParseStatus::EmptyValue);
    EXPECT_EQ(status_of(frame("35=|")), fix::ParseStatus::EmptyValue);
}

TEST(FixParser, ValuesMayContainEquals) {
    fix::MessageView<> message;
    const std::string input = frame("35=0|58=a=b=c|");
    ASSERT_TRUE(parse(input, message).ok());
    EXPECT_EQ(message.get(fix::tag::Text), "a=b=c");
}

TEST(FixParser, DataFieldsMayContainSoh) {
    fix::MessageView<> message;
    const std::string raw = frame("35=A|95=7|96=a|b=c|d|98=0|");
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
    fix::MessageView<> message;
    const std::string input = frame("35=A|95=7|98=0|96=abc|");
    ASSERT_TRUE(parse(input, message).ok());
    EXPECT_EQ(message.get(fix::tag::RawData), "abc");
}

TEST(FixParser, RejectsBadDataLength) {
    fix::MessageView<> message;
    EXPECT_EQ(status_of(frame("35=A|95=2|96=abc|")), fix::ParseStatus::BadDataLength);
    EXPECT_EQ(status_of(frame("35=A|95=9|96=abc|")), fix::ParseStatus::BadDataLength);
    EXPECT_EQ(status_of(frame("35=A|95=x|96=abc|")), fix::ParseStatus::BadDataLength);
    EXPECT_EQ(status_of(frame("35=A|95=0|96=abc|")), fix::ParseStatus::BadDataLength);
}

TEST(FixParser, RejectsMoreFieldsThanCapacity) {
    // 8, 9, 35 and 10 plus two body fields.
    const std::string six = frame("35=0|49=A|56=B|");
    fix::MessageView<6> fits;
    EXPECT_TRUE(fix::parse(six, fits).ok());
    EXPECT_EQ(fits.size(), 6u);

    fix::MessageView<5> no_room_for_trailer;
    EXPECT_EQ(fix::parse(six, no_room_for_trailer).status, fix::ParseStatus::TooManyFields);

    fix::MessageView<4> tight;
    EXPECT_TRUE(fix::parse(frame("35=0|"), tight).ok());
    EXPECT_EQ(fix::parse(frame("35=0|49=A|"), tight).status, fix::ParseStatus::TooManyFields);
}

TEST(FixParser, FindsSohAtEveryOffset) {
    // Values of every length around the eight byte scanning stride.
    std::string body = "35=0|";
    for (int length = 1; length <= 40; ++length) {
        body += std::to_string(1000 + length) + "=" + std::string(static_cast<std::size_t>(length), static_cast<char>('a' + length % 26)) + "|";
    }

    fix::MessageView<> message;
    const std::string input = frame(body);
    ASSERT_TRUE(parse(input, message).ok());
    for (int length = 1; length <= 40; ++length) {
        const std::optional<std::string_view> value = message.get(static_cast<fix::Tag>(1000 + length));
        ASSERT_TRUE(value.has_value());
        EXPECT_EQ(*value, std::string(static_cast<std::size_t>(length), static_cast<char>('a' + length % 26)));
    }
}

TEST(FixParser, KeepsHighBitBytes) {
    // UTF-8 text must survive, and must not trip the SOH scan.
    fix::MessageView<> message;
    const std::string input = frame("35=0|58=\xD0\x9F\xD1\x80\xD0\xB8\xD0\xB2\xD0\xB5\xD1\x82 \xE2\x82\xAC|");
    ASSERT_TRUE(parse(input, message).ok());
    EXPECT_EQ(message.get(fix::tag::Text), "\xD0\x9F\xD1\x80\xD0\xB8\xD0\xB2\xD0\xB5\xD1\x82 \xE2\x82\xAC");
}

TEST(FixParser, StatusNames) {
    EXPECT_EQ(fix::to_string(fix::ParseStatus::Ok), "Ok");
    EXPECT_EQ(fix::to_string(fix::ParseStatus::BadChecksum), "BadChecksum");
}

TEST(FixFieldConversion, Integers) {
    const auto as_int = [](const std::string_view text) {
        return fix::detail::parse_int<std::int64_t>(text);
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

    EXPECT_EQ(fix::detail::parse_int<std::uint64_t>("18446744073709551615"), std::numeric_limits<std::uint64_t>::max());
    EXPECT_FALSE(fix::detail::parse_int<std::uint64_t>("18446744073709551616").has_value());
    EXPECT_FALSE(fix::detail::parse_int<std::uint64_t>("-1").has_value());
    EXPECT_EQ(fix::detail::parse_int<std::uint8_t>("255"), 255);
    EXPECT_FALSE(fix::detail::parse_int<std::uint8_t>("256").has_value());
    EXPECT_EQ(fix::detail::parse_int<std::int8_t>("-128"), -128);
    EXPECT_FALSE(fix::detail::parse_int<std::int8_t>("128").has_value());
}

TEST(FixFieldConversion, Timestamps) {
    using namespace std::chrono;
    const auto at = [](const std::string_view text) {
        return fix::detail::parse_timestamp(text);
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

    // Only the years that nanoseconds since the epoch can hold.
    EXPECT_EQ(at("22620101-00:00:00"), sys_days(2262y / January / 1));
    EXPECT_EQ(at("16780101-00:00:00"), sys_days(1678y / January / 1));
    EXPECT_FALSE(at("99991231-23:59:59").has_value());
    EXPECT_FALSE(at("16000101-00:00:00").has_value());

    EXPECT_FALSE(at("20090107-18:15").has_value());
    EXPECT_FALSE(at("20090107 18:15:16").has_value());
    EXPECT_FALSE(at("20091307-18:15:16").has_value());
    EXPECT_FALSE(at("20230229-18:15:16").has_value());
    EXPECT_FALSE(at("20090107-24:00:00").has_value());
    EXPECT_FALSE(at("20090107-18:60:00").has_value());
    EXPECT_FALSE(at("20090107-18:15:61").has_value());
    EXPECT_FALSE(at("20090107-18:15:16.").has_value());
    EXPECT_FALSE(at("20090107-18:15:16.1234567890").has_value());
    EXPECT_FALSE(at("20090107-18:15:16,123").has_value());
    EXPECT_FALSE(at("20090107-18:15:16.12a").has_value());
}
