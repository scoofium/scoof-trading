#include <gtest/gtest.h>

#include <array>
#include <chrono>
#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <string_view>

#include "fix/FixParser.h"
#include "fix/FixWriter.h"

using namespace scoof;
using namespace std::chrono_literals;

namespace {
    std::string soh(std::string text) {
        for (char& c : text) {
            if (c == '|') {
                c = fix::SOH;
            }
        }

        return text;
    }

    std::string pipes(const std::string_view text) {
        std::string result(text);
        for (char& c : result) {
            if (c == fix::SOH) {
                c = '|';
            }
        }

        return result;
    }

    // Body fields only, with '|' for SOH: the writer output minus its header and trailer.
    std::string body_of(const std::string_view message) {
        const std::size_t body = message.find("\x01" "35=") + 1;
        return pipes(message.substr(body, message.size() - body - fix::TRAILER_SIZE));
    }

    // The value of a single field written through a fresh writer.
    template<typename T>
    std::string encoded(const T& value) {
        std::array<char, 256> buffer{};
        fix::Writer writer(buffer, "FIX.4.4");
        writer.begin("0").add(58, value);
        const std::optional<std::string_view> message = writer.finish();
        if (!message.has_value()) {
            return "<failed>";
        }

        const std::string body = body_of(*message);
        return body.substr(8, body.size() - 9);
    }
}

TEST(FixWriter, WritesKnownLogonByteForByte) {
    std::array<char, 512> buffer{};
    fix::Writer writer(buffer, "FIX.4.2");

    writer.begin(fix::msg_type::Logon)
        .add(fix::tag::SenderCompID, "SERVER")
        .add(fix::tag::TargetCompID, "CLIENT")
        .add(fix::tag::MsgSeqNum, 177)
        .add(fix::tag::SendingTime, std::chrono::sys_seconds(std::chrono::sys_days(2009y / std::chrono::January / 7) + 18h + 15min + 16s))
        .add(fix::tag::EncryptMethod, 0)
        .add(fix::tag::HeartBtInt, 30);

    const std::optional<std::string_view> message = writer.finish();
    ASSERT_TRUE(message.has_value());
    EXPECT_EQ(*message, soh("8=FIX.4.2|9=65|35=A|49=SERVER|56=CLIENT|34=177|52=20090107-18:15:16|98=0|108=30|10=062|"));

    // The message lives inside the caller's buffer.
    EXPECT_GE(message->data(), buffer.data());
    EXPECT_LE(message->data() + message->size(), buffer.data() + buffer.size());
}

TEST(FixWriter, CompileTimeTagsMatchRuntimeTags) {
    std::array<char, 512> first_buffer{};
    std::array<char, 512> second_buffer{};
    fix::Writer runtime(first_buffer, "FIX.4.4");
    fix::Writer baked(second_buffer, "FIX.4.4");

    runtime.begin(fix::msg_type::NewOrderSingle)
        .add(fix::tag::ClOrdID, "ORD-1")
        .add(fix::tag::Symbol, "BTCUSDT")
        .add(fix::tag::Side, '1')
        .add(fix::tag::OrderQty, fix::Decimal{5, 1})
        .add(fix::tag::Price, Fixed<2>(6712345, 2))
        .add(fix::tag::PossDupFlag, false)
        .add(fix::tag::DefaultApplVerID, 9);

    baked.begin(fix::msg_type::NewOrderSingle)
        .add<fix::tag::ClOrdID>("ORD-1")
        .add<fix::tag::Symbol>("BTCUSDT")
        .add<fix::tag::Side>('1')
        .add<fix::tag::OrderQty>(fix::Decimal{5, 1})
        .add<fix::tag::Price>(Fixed<2>(6712345, 2))
        .add<fix::tag::PossDupFlag>(false)
        .add<fix::tag::DefaultApplVerID>(9);

    const std::optional<std::string_view> expected = runtime.finish();
    const std::optional<std::string_view> actual = baked.finish();
    ASSERT_TRUE(expected.has_value());
    ASSERT_TRUE(actual.has_value());
    EXPECT_EQ(*actual, *expected);
    EXPECT_EQ(body_of(*actual), "35=D|11=ORD-1|55=BTCUSDT|54=1|38=0.5|44=67123.45|43=N|1137=9|");
}

TEST(FixWriter, EncodesStrings) {
    EXPECT_EQ(encoded("hello"), "hello");
    EXPECT_EQ(encoded(std::string_view("view")), "view");
    EXPECT_EQ(encoded(std::string("owned")), "owned");
    EXPECT_EQ(encoded('X'), "X");
}

TEST(FixWriter, EncodesBooleans) {
    EXPECT_EQ(encoded(true), "Y");
    EXPECT_EQ(encoded(false), "N");
}

TEST(FixWriter, EncodesIntegers) {
    EXPECT_EQ(encoded(0), "0");
    EXPECT_EQ(encoded(7), "7");
    EXPECT_EQ(encoded(10), "10");
    EXPECT_EQ(encoded(99), "99");
    EXPECT_EQ(encoded(100), "100");
    EXPECT_EQ(encoded(-42), "-42");
    EXPECT_EQ(encoded(std::uint8_t{200}), "200");
    EXPECT_EQ(encoded(std::int16_t{-300}), "-300");
    EXPECT_EQ(encoded(std::numeric_limits<std::int64_t>::max()), "9223372036854775807");
    EXPECT_EQ(encoded(std::numeric_limits<std::int64_t>::min()), "-9223372036854775808");
    EXPECT_EQ(encoded(std::numeric_limits<std::uint64_t>::max()), "18446744073709551615");
}

TEST(FixWriter, EncodesEveryDigitCount) {
    std::uint64_t value = 1;
    for (int digits = 1; digits <= 19; ++digits) {
        EXPECT_EQ(encoded(value), std::to_string(value));
        EXPECT_EQ(encoded(value * 10 - 1), std::to_string(value * 10 - 1));
        value *= 10;
    }
}

TEST(FixWriter, EncodesDecimals) {
    EXPECT_EQ(encoded(fix::Decimal{12345, 2}), "123.45");
    EXPECT_EQ(encoded(fix::Decimal{5, 3}), "0.005");
    EXPECT_EQ(encoded(fix::Decimal{0, 2}), "0.00");
    EXPECT_EQ(encoded(fix::Decimal{100, 2}), "1.00");
    EXPECT_EQ(encoded(fix::Decimal{42, 0}), "42");
    EXPECT_EQ(encoded(fix::Decimal{12345, 2, true}), "-123.45");
    EXPECT_EQ(encoded(fix::Decimal{0, 2, true}), "0.00");
    EXPECT_EQ(encoded(fix::Decimal{std::numeric_limits<std::uint64_t>::max(), 19}), "1.8446744073709551615");
    EXPECT_EQ(encoded(fix::Decimal{1, 20}), "<failed>");

    EXPECT_EQ(encoded(Fixed<4>(15000, 4)), "1.5000");
    EXPECT_EQ(encoded(Fixed<0>(7, 0)), "7");
}

TEST(FixWriter, EncodesTimestampsAtTheDurationPrecision) {
    using namespace std::chrono;
    const sys_time<nanoseconds> time = sys_days(2024y / March / 5) + 7h + 8min + 9s + 12345678ns;

    EXPECT_EQ(encoded(floor<seconds>(time)), "20240305-07:08:09");
    EXPECT_EQ(encoded(floor<milliseconds>(time)), "20240305-07:08:09.012");
    EXPECT_EQ(encoded(floor<microseconds>(time)), "20240305-07:08:09.012345");
    EXPECT_EQ(encoded(time), "20240305-07:08:09.012345678");
    EXPECT_EQ(encoded(sys_days(2024y / March / 5)), "20240305-00:00:00");
    EXPECT_EQ(encoded(sys_time<nanoseconds>{}), "19700101-00:00:00.000000000");
}

TEST(FixWriter, EncodesTimestampsBeforeTheEpoch) {
    using namespace std::chrono;
    EXPECT_EQ(encoded(sys_time<milliseconds>(-1ms)), "19691231-23:59:59.999");
    EXPECT_EQ(encoded(sys_seconds(sys_days(1900y / January / 1))), "19000101-00:00:00");
}

TEST(FixWriter, RejectsTimestampsOutsideFourDigitYears) {
    using namespace std::chrono;
    EXPECT_EQ(encoded(sys_seconds(sys_days(10000y / January / 1))), "<failed>");
    EXPECT_EQ(encoded(sys_seconds(sys_days(9999y / December / 31)) + 23h + 59min + 59s), "99991231-23:59:59");
}

TEST(FixWriter, WritesDataFieldsWithSoh) {
    std::array<char, 256> buffer{};
    fix::Writer writer(buffer, "FIX.4.4");
    const std::string payload = soh("a|b=c|d");
    writer.begin(fix::msg_type::Logon).add_data(fix::tag::RawDataLength, fix::tag::RawData, payload).add(fix::tag::EncryptMethod, 0);

    const std::optional<std::string_view> message = writer.finish();
    ASSERT_TRUE(message.has_value());
    EXPECT_EQ(body_of(*message), "35=A|95=7|96=a|b=c|d|98=0|");

    fix::MessageView<> parsed;
    ASSERT_TRUE(fix::parse(*message, parsed).ok());
    EXPECT_EQ(parsed.get(fix::tag::RawData), payload);
}

TEST(FixWriter, RoundTripsThroughTheParser) {
    using namespace std::chrono;
    const sys_time<microseconds> transact = sys_days(2025y / October / 1) + 13h + 45min + 1s + 250us;

    std::array<char, 1024> buffer{};
    fix::Writer writer(buffer, "FIXT.1.1");
    writer.begin(fix::msg_type::ExecutionReport)
        .add<fix::tag::SenderCompID>("BROKER")
        .add<fix::tag::TargetCompID>("CLIENT")
        .add<fix::tag::MsgSeqNum>(4242u)
        .add<fix::tag::OrderID>("O-77")
        .add<fix::tag::ExecType>('F')
        .add<fix::tag::OrdStatus>('2')
        .add<fix::tag::Symbol>("ETHUSDT")
        .add<fix::tag::Side>('2')
        .add<fix::tag::LastPx>(fix::Decimal{300125, 2})
        .add<fix::tag::LastQty>(Fixed<8>(125000000, 8))
        .add<fix::tag::LeavesQty>(0)
        .add<fix::tag::PossDupFlag>(true)
        .add<fix::tag::TransactTime>(transact)
        .add<fix::tag::Text>("partially filled = done");

    const std::optional<std::string_view> message = writer.finish();
    ASSERT_TRUE(message.has_value());

    fix::MessageView<> parsed;
    const fix::ParseResult result = fix::parse(*message, parsed);
    ASSERT_TRUE(result.ok()) << fix::to_string(result.status);
    EXPECT_EQ(result.consumed, message->size());
    EXPECT_EQ(parsed.begin_string(), "FIXT.1.1");
    EXPECT_EQ(parsed.msg_type(), fix::msg_type::ExecutionReport);
    EXPECT_EQ(parsed.get(fix::tag::SenderCompID), "BROKER");
    EXPECT_EQ(parsed.get_int<std::uint32_t>(fix::tag::MsgSeqNum), 4242u);
    EXPECT_EQ(parsed.get_char(fix::tag::ExecType), 'F');
    EXPECT_EQ(parsed.get_decimal(fix::tag::LastPx, 2)->raw(), 300125u);
    EXPECT_EQ(parsed.get_decimal(fix::tag::LastQty, 8)->raw(), 125000000u);
    EXPECT_EQ(parsed.get_int(fix::tag::LeavesQty), 0);
    EXPECT_EQ(parsed.get_bool(fix::tag::PossDupFlag), true);
    EXPECT_EQ(parsed.get_timestamp(fix::tag::TransactTime), transact);
    EXPECT_EQ(parsed.get(fix::tag::Text), "partially filled = done");
}

TEST(FixWriter, BodyLengthGrowsBeyondTheInitialDigits) {
    // A body of a few thousand bytes needs a four digit length, which must still sit
    // flush against the body.
    std::array<char, 8192> buffer{};
    fix::Writer writer(buffer, "FIX.4.4");
    const std::string text(3000, 'x');
    writer.begin(fix::msg_type::Heartbeat).add(fix::tag::Text, text);

    const std::optional<std::string_view> message = writer.finish();
    ASSERT_TRUE(message.has_value());
    EXPECT_TRUE(message->starts_with(soh("8=FIX.4.4|9=3009|35=0|58=")));

    fix::MessageView<> parsed;
    ASSERT_TRUE(fix::parse(*message, parsed).ok());
    EXPECT_EQ(parsed.body_length(), 3009u);
    EXPECT_EQ(parsed.get(fix::tag::Text), text);
}

TEST(FixWriter, ReusesTheBufferForTheNextMessage) {
    std::array<char, 256> buffer{};
    fix::Writer writer(buffer, "FIX.4.4");

    for (std::uint32_t sequence = 1; sequence <= 1000; ++sequence) {
        writer.begin(fix::msg_type::Heartbeat).add<fix::tag::MsgSeqNum>(sequence);
        const std::optional<std::string_view> message = writer.finish();
        ASSERT_TRUE(message.has_value());

        fix::MessageView<16> parsed;
        ASSERT_TRUE(fix::parse(*message, parsed).ok());
        EXPECT_EQ(parsed.get_int<std::uint32_t>(fix::tag::MsgSeqNum), sequence);
    }
}

TEST(FixWriter, FailsWhenTheBufferRunsOut) {
    std::array<char, 48> buffer{};
    fix::Writer writer(buffer, "FIX.4.4");
    writer.begin(fix::msg_type::Heartbeat).add(fix::tag::Text, std::string(64, 'x'));
    EXPECT_TRUE(writer.failed());
    EXPECT_FALSE(writer.finish().has_value());

    // Later fields are ignored rather than written after the gap.
    writer.add(fix::tag::MsgSeqNum, 1);
    EXPECT_FALSE(writer.finish().has_value());

    // begin() recovers the writer.
    writer.begin(fix::msg_type::Heartbeat);
    EXPECT_FALSE(writer.failed());
    const std::optional<std::string_view> message = writer.finish();
    ASSERT_TRUE(message.has_value());
    EXPECT_EQ(*message, soh("8=FIX.4.4|9=5|35=0|10=163|"));
}

TEST(FixWriter, FailsWhenOnlyTheTrailerDoesNotFit) {
    // Header gap of 15 bytes ("8=FIX.4.4|9=" plus two length digits and SOH), "35=0|",
    // and one byte short of the 7 byte trailer.
    std::array<char, 15 + 5 + 6> buffer{};
    fix::Writer writer(buffer, "FIX.4.4");
    writer.begin(fix::msg_type::Heartbeat);
    EXPECT_FALSE(writer.failed());
    EXPECT_FALSE(writer.finish().has_value());

    std::array<char, 15 + 5 + 7> exact{};
    fix::Writer fitting(exact, "FIX.4.4");
    fitting.begin(fix::msg_type::Heartbeat);
    const std::optional<std::string_view> message = fitting.finish();
    ASSERT_TRUE(message.has_value());
    EXPECT_EQ(message->data() + message->size(), exact.data() + exact.size());
}

TEST(FixWriter, FailsForUnusableSetup) {
    std::array<char, 8> tiny{};
    fix::Writer small(tiny, "FIX.4.4");
    small.begin(fix::msg_type::Heartbeat);
    EXPECT_TRUE(small.failed());
    EXPECT_FALSE(small.finish().has_value());

    std::array<char, 256> buffer{};
    fix::Writer long_begin(buffer, std::string(17, 'F'));
    long_begin.begin(fix::msg_type::Heartbeat);
    EXPECT_FALSE(long_begin.finish().has_value());
}

TEST(FixWriter, FinishIsNotRepeatable) {
    std::array<char, 256> buffer{};
    fix::Writer writer(buffer, "FIX.4.4");
    writer.begin(fix::msg_type::Heartbeat);
    EXPECT_TRUE(writer.finish().has_value());
    EXPECT_FALSE(writer.finish().has_value());
}

TEST(FixWriter, CopiesTheBeginString) {
    std::array<char, 256> buffer{};
    std::string begin_string = "FIX.4.4";
    fix::Writer writer(buffer, begin_string);
    begin_string = "garbage";

    writer.begin(fix::msg_type::Heartbeat);
    const std::optional<std::string_view> message = writer.finish();
    ASSERT_TRUE(message.has_value());
    EXPECT_TRUE(message->starts_with(soh("8=FIX.4.4|")));
}
