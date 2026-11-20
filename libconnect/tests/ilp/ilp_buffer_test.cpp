// Tests for IlpBuffer on its bytes alone: each type as QuestDB reads it, the escaping of
// names, symbols and strings, and the lines it refuses, which it keeps nothing of.

#include <array>
#include <chrono>
#include <cstdint>
#include <limits>
#include <string>
#include <string_view>
#include <vector>

#include <gtest/gtest.h>

#include "connect/ilp/IlpBuffer.h"
#include "connect/ilp/IlpDecimal.h"
#include "connect/ilp/IlpVersion.h"
#include "connect/ilp/error/IlpErrc.h"

namespace {
    using scoof::ilp::IlpBuffer;
    using scoof::ilp::IlpDecimal;
    using scoof::ilp::IlpTimestamp;
    using scoof::ilp::IlpVersion;
    using scoof::ilp::errc;
    using namespace std::chrono_literals;
    using namespace std::string_literals;

    constexpr IlpTimestamp T{1'700'000'000'123'456'789ns};

    // Bytes written as a string, for comparing binary values.
    std::string bytes(const std::initializer_list<int> values) {
        std::string result;
        for (const int value: values) {
            result.push_back(static_cast<char>(value));
        }
        return result;
    }

    // The error a line ends with, or none.
    template<typename Expected>
    errc error_of(const Expected& result) {
        EXPECT_FALSE(result) << "the line was taken";
        return result ? errc{} : result.error().error;
    }
}

TEST(IlpBufferTest, WritesALineOfSymbolsAndColumns) {
    IlpBuffer buffer(IlpVersion::v1);
    ASSERT_TRUE(buffer.table("trades")
                    .symbol("instrument", "BTCUSDT")
                    .symbol("side", "buy")
                    .int64("id", -42)
                    .boolean("maker", true)
                    .string("venue", "bybit")
                    .at(T));

    EXPECT_EQ(buffer.data(), "trades,instrument=BTCUSDT,side=buy id=-42i,maker=t,venue=\"bybit\" 1700000000123456789\n");
    EXPECT_EQ(buffer.rows(), 1u);
    EXPECT_EQ(buffer.size(), buffer.data().size());
}

TEST(IlpBufferTest, ALineMayHaveSymbolsAloneOrColumnsAlone) {
    IlpBuffer buffer(IlpVersion::v1);
    ASSERT_TRUE(buffer.table("a").symbol("s", "x").at(T));
    ASSERT_TRUE(buffer.table("b").boolean("f", false).at(T));
    EXPECT_EQ(buffer.data(), "a,s=x 1700000000123456789\nb f=f 1700000000123456789\n");
    EXPECT_EQ(buffer.rows(), 2u);
}

TEST(IlpBufferTest, AtNowLeavesTheTimeToTheServer) {
    IlpBuffer buffer(IlpVersion::v2);
    ASSERT_TRUE(buffer.table("t").int64("x", 1).at_now());
    EXPECT_EQ(buffer.data(), "t x=1i\n");
}

TEST(IlpBufferTest, TheDesignatedTimestampSaysItsUnitFromV2) {
    IlpBuffer buffer(IlpVersion::v2);
    ASSERT_TRUE(buffer.table("t").int64("x", 1).at(T));
    EXPECT_EQ(buffer.data(), "t x=1i 1700000000123456789n\n");
}

TEST(IlpBufferTest, TimestampColumnsAreNanosecondsFromV2AndMicrosecondsBefore) {
    IlpBuffer v1(IlpVersion::v1);
    ASSERT_TRUE(v1.table("t").timestamp("ts_local", T).at(T));
    EXPECT_EQ(v1.data(), "t ts_local=1700000000123456t 1700000000123456789\n");

    IlpBuffer v2(IlpVersion::v2);
    ASSERT_TRUE(v2.table("t").timestamp("ts_local", T).at(T));
    EXPECT_EQ(v2.data(), "t ts_local=1700000000123456789n 1700000000123456789n\n");
}

TEST(IlpBufferTest, CoarserTimesConvert) {
    IlpBuffer buffer(IlpVersion::v2);
    const std::chrono::sys_time<std::chrono::milliseconds> ms{1'700'000'000'123ms};
    ASSERT_TRUE(buffer.table("t").timestamp("ts", ms).at(ms));
    EXPECT_EQ(buffer.data(), "t ts=1700000000123000000n 1700000000123000000n\n");
}

TEST(IlpBufferTest, DoublesAreTextInV1) {
    IlpBuffer buffer(IlpVersion::v1);
    ASSERT_TRUE(buffer.table("t")
                    .float64("a", 1.5)
                    .float64("b", 0.1)
                    .float64("c", std::numeric_limits<double>::quiet_NaN())
                    .float64("d", std::numeric_limits<double>::infinity())
                    .float64("e", -std::numeric_limits<double>::infinity())
                    .at_now());
    EXPECT_EQ(buffer.data(), "t a=1.5,b=0.1,c=NaN,d=Infinity,e=-Infinity\n");
}

TEST(IlpBufferTest, DoublesAreBinaryLittleEndianFromV2) {
    IlpBuffer buffer(IlpVersion::v2);
    ASSERT_TRUE(buffer.table("t").float64("a", 1.5).at_now());
    // 1.5 is 0x3FF8000000000000.
    EXPECT_EQ(buffer.data(), "t a=="s + bytes({16, 0, 0, 0, 0, 0, 0, 0xF8, 0x3F}) + "\n");
}

TEST(IlpBufferTest, DecimalsAreTheirScaleAndTheFewestBytesOfTwosComplement) {
    IlpBuffer buffer(IlpVersion::v3);
    // QuestDB's own example: 123.45 at scale 2 is 12345, 0x3039.
    ASSERT_TRUE(buffer.table("t").decimal("price", IlpDecimal::of(std::int64_t{12345}, 2)).at_now());
    EXPECT_EQ(buffer.data(), "t price=="s + bytes({23, 2, 2, 0x30, 0x39}) + "\n");
}

TEST(IlpBufferTest, DecimalBytesKeepTheirSign) {
    const auto of = [](const IlpDecimal decimal) {
        const auto span = decimal.bytes();
        return std::vector<int>(span.begin(), span.end());
    };
    EXPECT_EQ(of(IlpDecimal::of(std::int64_t{0}, 0)), std::vector<int>{0x00});
    EXPECT_EQ(of(IlpDecimal::of(std::int64_t{127}, 0)), std::vector<int>{0x7F});
    EXPECT_EQ(of(IlpDecimal::of(std::int64_t{128}, 0)), (std::vector<int>{0x00, 0x80}));
    EXPECT_EQ(of(IlpDecimal::of(std::int64_t{-1}, 0)), std::vector<int>{0xFF});
    EXPECT_EQ(of(IlpDecimal::of(std::int64_t{-128}, 0)), std::vector<int>{0x80});
    EXPECT_EQ(of(IlpDecimal::of(std::int64_t{-129}, 0)), (std::vector<int>{0xFF, 0x7F}));
    EXPECT_EQ(of(IlpDecimal::of(std::numeric_limits<std::int64_t>::min(), 0)), (std::vector<int>{0x80, 0, 0, 0, 0, 0, 0, 0}));
    // An unsigned value with its top bit set takes a ninth byte, so as not to read as negative.
    EXPECT_EQ(of(IlpDecimal::of(std::numeric_limits<std::uint64_t>::max(), 0)),
              (std::vector<int>{0x00, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF}));
    EXPECT_EQ(IlpDecimal::of(std::uint64_t{5}, 8).scale(), 8);
}

TEST(IlpBufferTest, ArraysAreTheirShapeThenTheirValuesLittleEndian) {
    IlpBuffer buffer(IlpVersion::v2);
    const std::array<std::size_t, 2> shape{2, 1};
    const std::array values{1.5, -2.0};
    ASSERT_TRUE(buffer.table("books").float64_array("bids", shape, values).at_now());
    // -2.0 is 0xC000000000000000.
    EXPECT_EQ(buffer.data(), "books bids=="s + bytes({14, 10, 2, 2, 0, 0, 0, 1, 0, 0, 0}) + bytes({0, 0, 0, 0, 0, 0, 0xF8, 0x3F})
                                 + bytes({0, 0, 0, 0, 0, 0, 0, 0xC0}) + "\n");
}

TEST(IlpBufferTest, AOneDimensionalArrayIsItsValues) {
    IlpBuffer buffer(IlpVersion::v2);
    const std::array values{1.5};
    ASSERT_TRUE(buffer.table("t").float64_array("a", values).at_now());
    EXPECT_EQ(buffer.data(), "t a=="s + bytes({14, 10, 1, 1, 0, 0, 0}) + bytes({0, 0, 0, 0, 0, 0, 0xF8, 0x3F}) + "\n");
}

TEST(IlpBufferTest, AnEmptyArrayIsTaken) {
    IlpBuffer buffer(IlpVersion::v2);
    ASSERT_TRUE(buffer.table("t").float64_array("a", std::span<const double>{}).at_now());
    EXPECT_EQ(buffer.data(), "t a=="s + bytes({14, 10, 1, 0, 0, 0, 0}) + "\n");
}

TEST(IlpBufferTest, ArraysOfAnInvalidShapeAreRefused) {
    const std::array values{1.0, 2.0, 3.0};
    {
        IlpBuffer buffer(IlpVersion::v2);
        const std::array<std::size_t, 2> shape{2, 2};
        EXPECT_EQ(error_of(buffer.table("t").float64_array("a", shape, values).at_now()), errc::invalid_array);
    }
    {
        IlpBuffer buffer(IlpVersion::v2);
        EXPECT_EQ(error_of(buffer.table("t").float64_array("a", std::span<const std::size_t>{}, values).at_now()), errc::invalid_array);
    }
    {
        IlpBuffer buffer(IlpVersion::v2);
        const std::vector<std::size_t> shape(IlpBuffer::MAX_ARRAY_DIMENSIONS + 1, 1);
        EXPECT_EQ(error_of(buffer.table("t").float64_array("a", shape, std::span(values).first(1)).at_now()), errc::invalid_array);
    }
    {
        IlpBuffer buffer(IlpVersion::v2);
        const std::array<std::size_t, 2> shape{IlpBuffer::MAX_ARRAY_DIMENSION_LENGTH + 1, 0};
        EXPECT_EQ(error_of(buffer.table("t").float64_array("a", shape, std::span<const double>{}).at_now()), errc::invalid_array);
    }
}

TEST(IlpBufferTest, ColumnsTheVersionCannotWriteAreRefused) {
    IlpBuffer v1(IlpVersion::v1);
    const std::array values{1.0};
    EXPECT_EQ(error_of(v1.table("t").float64_array("a", values).at_now()), errc::needs_newer_version);
    IlpBuffer v2(IlpVersion::v2);
    EXPECT_EQ(error_of(v2.table("t").decimal("d", IlpDecimal::of(std::int64_t{1}, 0)).at_now()), errc::needs_newer_version);
}

TEST(IlpBufferTest, ADecimalScaleAbove76IsRefused) {
    IlpBuffer buffer(IlpVersion::v3);
    ASSERT_TRUE(buffer.table("t").decimal("d", IlpDecimal::of(std::int64_t{1}, 76)).at_now());
    EXPECT_EQ(error_of(buffer.table("t").decimal("d", IlpDecimal::of(std::int64_t{1}, 77)).at_now()), errc::invalid_decimal);
}

TEST(IlpBufferTest, NamesAndSymbolsEscapeWhatWouldEndThem) {
    IlpBuffer buffer(IlpVersion::v1);
    ASSERT_TRUE(buffer.table("my table=1").symbol("a b", "x,y=z w\\v").int64("c=d", 1).at_now());
    EXPECT_EQ(buffer.data(), "my\\ table\\=1,a\\ b=x\\,y\\=z\\ w\\\\v c\\=d=1i\n");
}

TEST(IlpBufferTest, NewlinesInSymbolsAreEscaped) {
    IlpBuffer buffer(IlpVersion::v1);
    ASSERT_TRUE(buffer.table("t").symbol("s", "a\nb\rc").at_now());
    EXPECT_EQ(buffer.data(), "t,s=a\\\nb\\\rc\n");
}

TEST(IlpBufferTest, StringsEscapeQuotesBackslashesAndNewlines) {
    IlpBuffer buffer(IlpVersion::v1);
    ASSERT_TRUE(buffer.table("t").string("s", "say \"hi\"\\\nbye, = ok").at_now());
    EXPECT_EQ(buffer.data(), "t s=\"say \\\"hi\\\"\\\\\\\nbye, = ok\"\n");
}

TEST(IlpBufferTest, UnicodeIsTaken) {
    IlpBuffer buffer(IlpVersion::v1);
    ASSERT_TRUE(buffer.table("сделки").symbol("инструмент", "BTC₮").string("note", "日本").at_now());
    EXPECT_EQ(buffer.data(), "сделки,инструмент=BTC₮ note=\"日本\"\n");
}

TEST(IlpBufferTest, NamesQuestDbDoesNotTakeAreRefused) {
    const auto table = [](const std::string_view name) {
        IlpBuffer buffer(IlpVersion::v1);
        return error_of(buffer.table(name).int64("x", 1).at_now());
    };
    for (const std::string_view name: {"", "a?b", "a,b", "a'b", "a\"b", "a\\b", "a/b", "a:b", "a(b", "a)b", "a+b", "a*b", "a%b", "a~b", ".a",
                                       "a.", "a..b", "a\nb", "a\rb", "a\001b", "a\177b", "a\357\273\277b"}) {
        EXPECT_EQ(table(name), errc::invalid_table_name) << name;
    }
    // What a table's name takes and a column's does not.
    IlpBuffer buffer(IlpVersion::v1);
    ASSERT_TRUE(buffer.table("a.b-c").int64("x", 1).at_now());

    const auto column = [](const std::string_view name) {
        IlpBuffer buffer(IlpVersion::v1);
        return error_of(buffer.table("t").int64(name, 1).at_now());
    };
    for (const std::string_view name: {"", "a.b", "a-b", "a?b", "a,b", "a\\b", "a/b", "a~b", "a\nb"}) {
        EXPECT_EQ(column(name), errc::invalid_column_name) << name;
    }
    IlpBuffer symbols(IlpVersion::v1);
    EXPECT_EQ(error_of(symbols.table("t").symbol("a.b", "x").at_now()), errc::invalid_column_name);
}

TEST(IlpBufferTest, NamesLongerThanTheLimitAreRefused) {
    IlpBuffer buffer(IlpVersion::v1, 4);
    ASSERT_TRUE(buffer.table("abcd").int64("wxyz", 1).at_now());
    const auto refused = buffer.table("abcde").int64("x", 1).at_now();
    ASSERT_FALSE(refused);
    EXPECT_EQ(refused.error().error, errc::name_too_long);
    EXPECT_EQ(refused.error().name, "abcde");
    // In bytes: "ыы" is four.
    ASSERT_TRUE(buffer.table("ыы").int64("x", 1).at_now());
    EXPECT_EQ(error_of(buffer.table("t").int64("ыыы", 1).at_now()), errc::name_too_long);
}

TEST(IlpBufferTest, TextThatIsNotUtf8IsRefused) {
    for (const std::string_view text: {"\xFF", "\xC0\x80", "\xED\xA0\x80", "\xE2\x82", "\xF4\x90\x80\x80"}) {
        IlpBuffer buffer(IlpVersion::v1);
        EXPECT_EQ(error_of(buffer.table("t").symbol("s", text).at_now()), errc::invalid_utf8);
        EXPECT_EQ(error_of(buffer.table("t").string("s", text).at_now()), errc::invalid_utf8);
        EXPECT_EQ(error_of(buffer.table(text).int64("x", 1).at_now()), errc::invalid_utf8);
        EXPECT_TRUE(buffer.empty());
    }
}

TEST(IlpBufferTest, ARefusedLineLeavesTheLinesBefore) {
    IlpBuffer buffer(IlpVersion::v1);
    ASSERT_TRUE(buffer.table("t").int64("x", 1).at_now());
    const auto refused = buffer.table("t").int64("x", 2).int64("bad.name", 3).int64("y", 4).at_now();
    ASSERT_FALSE(refused);
    EXPECT_EQ(refused.error().error, errc::invalid_column_name);
    EXPECT_EQ(refused.error().name, "bad.name");
    ASSERT_TRUE(buffer.table("t").int64("x", 5).at_now());

    EXPECT_EQ(buffer.data(), "t x=1i\nt x=5i\n");
    EXPECT_EQ(buffer.rows(), 2u);
}

TEST(IlpBufferTest, TheFirstFaultOfALineIsTheOneSaid) {
    IlpBuffer buffer(IlpVersion::v1);
    const auto refused = buffer.table("t").int64("a.b", 1).string("c", "\xFF").at_now();
    ASSERT_FALSE(refused);
    EXPECT_EQ(refused.error().error, errc::invalid_column_name);
    EXPECT_EQ(refused.error().name, "a.b");
}

TEST(IlpBufferTest, ASymbolAfterAColumnIsRefused) {
    IlpBuffer buffer(IlpVersion::v1);
    EXPECT_EQ(error_of(buffer.table("t").int64("x", 1).symbol("s", "v").at_now()), errc::symbol_after_column);
}

TEST(IlpBufferTest, ALineOfNothingIsRefused) {
    IlpBuffer buffer(IlpVersion::v1);
    EXPECT_EQ(error_of(buffer.table("t").at_now()), errc::empty_line);
    // An escaped comma in the table's name is no symbol.
    EXPECT_EQ(error_of(buffer.table("a,b").at_now()), errc::invalid_table_name);
    EXPECT_EQ(error_of(buffer.table("a b").at_now()), errc::empty_line);
    EXPECT_TRUE(buffer.empty());
}

TEST(IlpBufferTest, ColumnsBeforeATableAreRefused) {
    IlpBuffer buffer(IlpVersion::v1);
    EXPECT_EQ(error_of(buffer.int64("x", 1).at_now()), errc::no_line);
    EXPECT_EQ(error_of(buffer.symbol("s", "v").at_now()), errc::no_line);
    EXPECT_EQ(error_of(buffer.at_now()), errc::no_line);
    EXPECT_TRUE(buffer.empty());
    EXPECT_EQ(buffer.data(), "");
}

TEST(IlpBufferTest, ALineNotEndedIsRefusedWithTheNext) {
    IlpBuffer buffer(IlpVersion::v1);
    buffer.table("t").int64("x", 1);
    EXPECT_EQ(buffer.data(), "");
    const auto refused = buffer.table("u").int64("y", 2).at_now();
    ASSERT_FALSE(refused);
    EXPECT_EQ(refused.error().error, errc::line_unfinished);
    ASSERT_TRUE(buffer.table("v").int64("z", 3).at_now());
    EXPECT_EQ(buffer.data(), "v z=3i\n");
}

TEST(IlpBufferTest, TimesBefore1970AreRefused) {
    IlpBuffer buffer(IlpVersion::v2);
    const IlpTimestamp before{-1ns};
    EXPECT_EQ(error_of(buffer.table("t").int64("x", 1).at(before)), errc::negative_timestamp);
    EXPECT_EQ(error_of(buffer.table("t").timestamp("ts", before).at_now()), errc::negative_timestamp);
    ASSERT_TRUE(buffer.table("t").timestamp("ts", IlpTimestamp{}).at(IlpTimestamp{}));
    EXPECT_EQ(buffer.data(), "t ts=0n 0n\n");
}

TEST(IlpBufferTest, ReleaseTakesTheWholeLinesAndKeepsTheOneBegun) {
    IlpBuffer buffer(IlpVersion::v1);
    ASSERT_TRUE(buffer.table("t").int64("x", 1).at_now());
    buffer.table("t").int64("x", 2);

    EXPECT_EQ(buffer.release(), "t x=1i\n");
    EXPECT_TRUE(buffer.empty());
    EXPECT_EQ(buffer.size(), 0u);
    ASSERT_TRUE(buffer.int64("y", 3).at_now());
    EXPECT_EQ(buffer.data(), "t x=2i,y=3i\n");
}

TEST(IlpBufferTest, ClearTakesEverything) {
    IlpBuffer buffer(IlpVersion::v1);
    ASSERT_TRUE(buffer.table("t").int64("x", 1).at_now());
    buffer.table("t").int64("x", 2);
    buffer.clear();
    EXPECT_TRUE(buffer.empty());
    ASSERT_TRUE(buffer.table("u").int64("x", 3).at_now());
    EXPECT_EQ(buffer.data(), "u x=3i\n");
}

TEST(IlpBufferTest, DiscardLineTakesOutTheLineBegunAlone) {
    IlpBuffer buffer(IlpVersion::v1);
    ASSERT_TRUE(buffer.table("t").int64("x", 1).at_now());
    buffer.table("t").int64("bad.name", 2);
    buffer.discard_line();
    EXPECT_EQ(buffer.data(), "t x=1i\n");
    // Nothing of it is left to refuse the next.
    ASSERT_TRUE(buffer.table("u").int64("y", 3).at_now());
    EXPECT_EQ(buffer.data(), "t x=1i\nu y=3i\n");
    buffer.discard_line(); // with none begun, nothing
    EXPECT_EQ(buffer.rows(), 2u);
}

TEST(IlpErrcTest, EveryCodeHasAMessage) {
    for (auto e = static_cast<int>(errc::invalid_table_name); e <= static_cast<int>(errc::protocol_error); ++e) {
        const std::error_code code = static_cast<errc>(e);
        EXPECT_FALSE(code.message().empty()) << e;
        EXPECT_STREQ(code.category().name(), "scoof.ilp");
    }
}
