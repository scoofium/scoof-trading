#include <gtest/gtest.h>

#include <cstring>
#include <string>
#include <string_view>
#include <type_traits>
#include <unordered_map>
#include <unordered_set>

#include "tools/StaticString.h"

using scoof::StaticString;

// The size byte packs in front of the buffer, so a 7 character symbol is one word.
static_assert(sizeof(StaticString<7>) == 8);
static_assert(sizeof(StaticString<15>) == 16);
static_assert(sizeof(StaticString<255>) == 256);
static_assert(alignof(StaticString<7>) == 1);

static_assert(std::is_trivially_copyable_v<StaticString<8>>);
static_assert(std::is_trivially_destructible_v<StaticString<8>>);
static_assert(std::is_nothrow_default_constructible_v<StaticString<8>>);

// The whole interface must be usable in constant expressions.
static_assert(StaticString<8>().empty());
static_assert(StaticString<8>("BTCUSDT").size() == 7);
static_assert(StaticString<8>::from("ETH")->view() == "ETH");
static_assert(!StaticString<2>::from("ETH").has_value());
static_assert(StaticString<2>::truncated("ETH") == "ET");
static_assert(StaticString<8>("BTC").starts_with("BT"));

// The deduction guide sizes the capacity to the literal.
static_assert(std::is_same_v<decltype(StaticString("BTCUSDT")), StaticString<7>>);
static_assert(StaticString("BTCUSDT").full());

// A literal that does not fit is rejected at compile time rather than truncated.
template<typename T>
concept HoldsSymbol = requires { T("BTCUSDT"); };

static_assert(HoldsSymbol<StaticString<8>>);
static_assert(HoldsSymbol<StaticString<7>>);
static_assert(!HoldsSymbol<StaticString<6>>);

constexpr StaticString<8> built_at_compile_time() noexcept {
    StaticString<8> symbol;
    if (!symbol.push_back('B') || !symbol.append("TC") || !symbol.push_back('X')) {
        return StaticString<8>();
    }

    if (!symbol.pop_back()) {
        return StaticString<8>();
    }

    return symbol;
}

static_assert(built_at_compile_time() == "BTC");

TEST(StaticString, DefaultConstructsEmpty) {
    const StaticString<8> symbol;
    EXPECT_TRUE(symbol.empty());
    EXPECT_FALSE(symbol.full());
    EXPECT_EQ(symbol.size(), 0u);
    EXPECT_EQ(symbol.view(), "");
    EXPECT_EQ(symbol.begin(), symbol.end());
}

TEST(StaticString, ConstructsFromLiteral) {
    const StaticString<8> symbol = "BTCUSDT";
    EXPECT_EQ(symbol.size(), 7u);
    EXPECT_EQ(symbol.view(), "BTCUSDT");
    EXPECT_FALSE(symbol.full());
}

TEST(StaticString, ConstructsFromLiteralThatExactlyFills) {
    const StaticString<7> symbol = "BTCUSDT";
    EXPECT_EQ(symbol.size(), 7u);
    EXPECT_TRUE(symbol.full());
    EXPECT_EQ(symbol.view(), "BTCUSDT");
}

TEST(StaticString, ConstructsFromEmptyLiteral) {
    const StaticString<8> symbol = "";
    EXPECT_TRUE(symbol.empty());
    EXPECT_EQ(symbol.view(), "");
}

TEST(StaticString, CapacityIsIndependentOfSize) {
    const StaticString<8> symbol = "BTC";
    EXPECT_EQ(symbol.capacity(), 8u);
    EXPECT_EQ(symbol.max_size(), 8u);
    EXPECT_EQ(StaticString<8>::capacity(), 8u);
    EXPECT_EQ(symbol.size(), 3u);
    EXPECT_EQ(symbol.length(), 3u);
}

TEST(StaticString, FromAcceptsAnythingUpToCapacity) {
    EXPECT_EQ(StaticString<8>::from("")->size(), 0u);
    EXPECT_EQ(StaticString<8>::from("BTC")->view(), "BTC");
    EXPECT_EQ(StaticString<8>::from("BTCUSDTX")->view(), "BTCUSDTX");
    EXPECT_TRUE(StaticString<8>::from("BTCUSDTX")->full());
}

TEST(StaticString, FromRejectsOversizedInput) {
    EXPECT_FALSE(StaticString<8>::from("BTCUSDTXX").has_value());
    EXPECT_FALSE(StaticString<1>::from("AB").has_value());
    EXPECT_FALSE(StaticString<255>::from(std::string(256, 'x')).has_value());
    EXPECT_TRUE(StaticString<255>::from(std::string(255, 'x')).has_value());
}

TEST(StaticString, FromAcceptsStdStringAndView) {
    const std::string symbol = "BTCUSDT";
    EXPECT_EQ(StaticString<8>::from(symbol)->view(), "BTCUSDT");
    EXPECT_EQ(StaticString<8>::from(std::string_view(symbol))->view(), "BTCUSDT");
}

TEST(StaticString, FromRespectsViewBounds) {
    // Not NUL terminated, and shorter than the buffer it points into.
    const char buffer[] = "BTCUSDT";
    EXPECT_EQ(StaticString<8>::from(std::string_view(buffer, 3))->view(), "BTC");
    EXPECT_EQ(StaticString<8>::from(std::string_view(buffer, 3))->size(), 3u);
}

TEST(StaticString, FromKeepsEmbeddedNulBytes) {
    const StaticString<8> symbol = *StaticString<8>::from(std::string_view("A\0B", 3));
    EXPECT_EQ(symbol.size(), 3u);
    EXPECT_EQ(symbol[1], '\0');
    EXPECT_EQ(symbol.view(), std::string_view("A\0B", 3));
    EXPECT_NE(symbol.view(), "A");
}

TEST(StaticString, TruncatedKeepsTheLeadingCharacters) {
    EXPECT_EQ(StaticString<3>::truncated("BTCUSDT").view(), "BTC");
    EXPECT_EQ(StaticString<3>::truncated("BTCUSDT").size(), 3u);
    EXPECT_EQ(StaticString<8>::truncated("BTC").view(), "BTC");
    EXPECT_EQ(StaticString<8>::truncated("").view(), "");
    EXPECT_EQ(StaticString<1>::truncated("BTC").view(), "B");
}

TEST(StaticString, ConvertsToStringViewImplicitly) {
    const StaticString<8> symbol = "BTC";
    const std::string_view view = symbol;
    EXPECT_EQ(view, "BTC");
    EXPECT_EQ(view.data(), symbol.data());

    const std::string copy(symbol);
    EXPECT_EQ(copy, "BTC");
}

TEST(StaticString, ExposesElementsByIndex) {
    const StaticString<8> symbol = "BTC";
    EXPECT_EQ(symbol[0], 'B');
    EXPECT_EQ(symbol[2], 'C');
    EXPECT_EQ(symbol.front(), 'B');
    EXPECT_EQ(symbol.back(), 'C');
}

TEST(StaticString, AtChecksBounds) {
    const StaticString<8> symbol = "BTC";
    EXPECT_EQ(symbol.at(0), 'B');
    EXPECT_EQ(symbol.at(2), 'C');
    // Inside the buffer but past the size, so still out of range.
    EXPECT_FALSE(symbol.at(3).has_value());
    EXPECT_FALSE(symbol.at(8).has_value());
    EXPECT_FALSE(symbol.at(1000).has_value());
    EXPECT_FALSE(StaticString<8>().at(0).has_value());
}

TEST(StaticString, IndexIsWritable) {
    StaticString<8> symbol = "BTC";
    symbol[0] = 'E';
    EXPECT_EQ(symbol.view(), "ETC");
    EXPECT_EQ(symbol.size(), 3u);
}

TEST(StaticString, IteratesOverTheValueOnly) {
    const StaticString<8> symbol = "BTC";
    EXPECT_EQ(std::string(symbol.begin(), symbol.end()), "BTC");
    EXPECT_EQ(symbol.end() - symbol.begin(), 3);
    EXPECT_EQ(symbol.cend() - symbol.cbegin(), 3);

    std::string collected;
    for (const char letter : symbol) {
        collected.push_back(letter);
    }

    EXPECT_EQ(collected, "BTC");
}

TEST(StaticString, MutableIteratorsWriteInPlace) {
    StaticString<8> symbol = "btc";
    for (char& letter : symbol) {
        letter = static_cast<char>(letter - ('a' - 'A'));
    }

    EXPECT_EQ(symbol.view(), "BTC");
}

TEST(StaticString, MatchesPrefixesSuffixesAndSubstrings) {
    const StaticString<8> symbol = "BTCUSDT";
    EXPECT_TRUE(symbol.starts_with("BTC"));
    EXPECT_TRUE(symbol.starts_with(""));
    EXPECT_FALSE(symbol.starts_with("ETH"));
    EXPECT_FALSE(symbol.starts_with("BTCUSDTX"));
    EXPECT_TRUE(symbol.ends_with("USDT"));
    EXPECT_FALSE(symbol.ends_with("BTC"));
    EXPECT_TRUE(symbol.contains("CUS"));
    EXPECT_FALSE(symbol.contains("XYZ"));
}

TEST(StaticString, PushBackFillsUpToCapacity) {
    StaticString<3> symbol;
    EXPECT_TRUE(symbol.push_back('B'));
    EXPECT_TRUE(symbol.push_back('T'));
    EXPECT_TRUE(symbol.push_back('C'));
    EXPECT_TRUE(symbol.full());
    EXPECT_EQ(symbol.view(), "BTC");

    EXPECT_FALSE(symbol.push_back('X'));
    EXPECT_EQ(symbol.view(), "BTC");
    EXPECT_EQ(symbol.size(), 3u);
}

TEST(StaticString, PopBackShrinksAndStopsAtEmpty) {
    StaticString<8> symbol = "BTC";
    EXPECT_TRUE(symbol.pop_back());
    EXPECT_EQ(symbol.view(), "BT");
    EXPECT_TRUE(symbol.pop_back());
    EXPECT_TRUE(symbol.pop_back());
    EXPECT_TRUE(symbol.empty());
    EXPECT_FALSE(symbol.pop_back());
    EXPECT_EQ(symbol.size(), 0u);
}

TEST(StaticString, AppendConcatenates) {
    StaticString<8> symbol = "BTC";
    EXPECT_TRUE(symbol.append("USD"));
    EXPECT_EQ(symbol.view(), "BTCUSD");
    EXPECT_TRUE(symbol.append("T"));
    EXPECT_EQ(symbol.view(), "BTCUSDT");
    EXPECT_TRUE(symbol.append(""));
    EXPECT_EQ(symbol.view(), "BTCUSDT");
}

TEST(StaticString, AppendIsAllOrNothing) {
    StaticString<8> symbol = "BTCUSD";
    EXPECT_FALSE(symbol.append("TXY"));
    EXPECT_EQ(symbol.view(), "BTCUSD");
    EXPECT_EQ(symbol.size(), 6u);

    // Exactly filling the remaining room still succeeds.
    EXPECT_TRUE(symbol.append("TX"));
    EXPECT_TRUE(symbol.full());
    EXPECT_FALSE(symbol.append("Y"));
    EXPECT_EQ(symbol.view(), "BTCUSDTX");
}

TEST(StaticString, AppendAcceptsAnotherStaticString) {
    StaticString<8> symbol = "BTC";
    const StaticString<4> quote = "USDT";
    EXPECT_TRUE(symbol.append(quote));
    EXPECT_EQ(symbol.view(), "BTCUSDT");
}

TEST(StaticString, AssignReplacesTheWholeValue) {
    StaticString<8> symbol = "BTCUSDT";
    EXPECT_TRUE(symbol.assign("ETH"));
    EXPECT_EQ(symbol.view(), "ETH");
    EXPECT_EQ(symbol.size(), 3u);

    EXPECT_TRUE(symbol.assign(""));
    EXPECT_TRUE(symbol.empty());
}

TEST(StaticString, AssignLeavesTheValueIntactWhenItDoesNotFit) {
    StaticString<8> symbol = "BTC";
    EXPECT_FALSE(symbol.assign("BTCUSDTXY"));
    EXPECT_EQ(symbol.view(), "BTC");
}

TEST(StaticString, ClearEmptiesTheString) {
    StaticString<8> symbol = "BTCUSDT";
    symbol.clear();
    EXPECT_TRUE(symbol.empty());
    EXPECT_EQ(symbol.size(), 0u);
    EXPECT_EQ(symbol.view(), "");
    EXPECT_TRUE(symbol.push_back('E'));
    EXPECT_EQ(symbol.view(), "E");
}

TEST(StaticString, ResizeOnlyShrinks) {
    StaticString<8> symbol = "BTCUSDT";
    EXPECT_TRUE(symbol.resize(3));
    EXPECT_EQ(symbol.view(), "BTC");
    EXPECT_TRUE(symbol.resize(3));
    EXPECT_EQ(symbol.view(), "BTC");

    EXPECT_FALSE(symbol.resize(4));
    EXPECT_FALSE(symbol.resize(8));
    EXPECT_EQ(symbol.view(), "BTC");

    EXPECT_TRUE(symbol.resize(0));
    EXPECT_TRUE(symbol.empty());
}

TEST(StaticString, KeepsTheTailZeroed) {
    StaticString<8> symbol = "BTCUSDT";
    EXPECT_EQ(symbol.data()[7], '\0');

    ASSERT_TRUE(symbol.resize(3));
    EXPECT_EQ(symbol.data()[3], '\0');
    EXPECT_EQ(symbol.data()[6], '\0');

    ASSERT_TRUE(symbol.pop_back());
    EXPECT_EQ(symbol.data()[2], '\0');

    symbol.clear();
    for (std::size_t i = 0; i < symbol.capacity(); ++i) {
        EXPECT_EQ(symbol.data()[i], '\0') << "byte " << i;
    }
}

TEST(StaticString, EqualValuesHaveEqualBytes) {
    // Every path to the same value must produce the same object representation, so
    // hashing or comparing the raw bytes stays consistent.
    StaticString<8> built;
    ASSERT_TRUE(built.append("BTCUSDT"));
    ASSERT_TRUE(built.resize(3));

    StaticString<8> assigned = "ETHUSDT";
    ASSERT_TRUE(assigned.assign("BTC"));

    const StaticString<8> literal = "BTC";

    EXPECT_EQ(std::memcmp(&built, &literal, sizeof(literal)), 0);
    EXPECT_EQ(std::memcmp(&assigned, &literal, sizeof(literal)), 0);
}

TEST(StaticString, CopiesAreIndependent) {
    StaticString<8> original = "BTC";
    StaticString<8> copy = original;
    EXPECT_EQ(copy, original);

    ASSERT_TRUE(copy.append("USDT"));
    EXPECT_EQ(copy.view(), "BTCUSDT");
    EXPECT_EQ(original.view(), "BTC");

    original = copy;
    EXPECT_EQ(original.view(), "BTCUSDT");
}

TEST(StaticString, ComparesWithSameCapacity) {
    const StaticString<8> btc = "BTC";
    const StaticString<8> same = "BTC";
    const StaticString<8> eth = "ETH";

    EXPECT_EQ(btc, same);
    EXPECT_NE(btc, eth);
    EXPECT_LT(btc, eth);
    EXPECT_GT(eth, btc);
    EXPECT_LE(btc, same);
    EXPECT_GE(btc, same);
}

TEST(StaticString, ComparesAcrossCapacities) {
    const StaticString<4> narrow = "BTC";
    const StaticString<32> wide = "BTC";
    const StaticString<32> longer = "BTCUSDT";

    EXPECT_EQ(narrow, wide);
    EXPECT_EQ(wide, narrow);
    EXPECT_NE(narrow, longer);
    // A prefix orders before the longer string it prefixes.
    EXPECT_LT(narrow, longer);
    EXPECT_GT(longer, narrow);
}

TEST(StaticString, ComparesWithStandardStringTypes) {
    const StaticString<8> symbol = "BTC";

    EXPECT_EQ(symbol, "BTC");
    EXPECT_EQ("BTC", symbol);
    EXPECT_NE(symbol, "ETH");

    EXPECT_EQ(symbol, std::string("BTC"));
    EXPECT_EQ(std::string("BTC"), symbol);

    EXPECT_EQ(symbol, std::string_view("BTC"));
    EXPECT_EQ(std::string_view("BTC"), symbol);

    EXPECT_LT(symbol, std::string_view("ETH"));
    EXPECT_GT(std::string_view("ETH"), symbol);
}

TEST(StaticString, OrdersLexicographically) {
    EXPECT_TRUE(StaticString<8>("") < StaticString<8>("A"));
    EXPECT_TRUE(StaticString<8>("A") < StaticString<8>("AA"));
    EXPECT_TRUE(StaticString<8>("AA") < StaticString<8>("AB"));
    // Comparison is by unsigned-free char order, exactly like std::string_view.
    EXPECT_EQ(StaticString<8>("AB") <=> StaticString<8>("AB"), std::strong_ordering::equal);
    EXPECT_EQ(StaticString<8>("AB") <=> std::string_view("AC"), std::strong_ordering::less);
}

TEST(StaticString, HashesLikeTheEquivalentView) {
    const StaticString<8> symbol = "BTCUSDT";
    const std::hash<StaticString<8>> hasher;

    EXPECT_EQ(hasher(symbol), std::hash<std::string_view>{}(std::string_view("BTCUSDT")));
    EXPECT_EQ(hasher(symbol), std::hash<StaticString<16>>{}(StaticString<16>("BTCUSDT")));
    EXPECT_EQ(hasher(StaticString<8>()), std::hash<std::string_view>{}(std::string_view()));
}

TEST(StaticString, WorksAsAnUnorderedKey) {
    std::unordered_map<StaticString<8>, int> books;
    books[StaticString<8>("BTCUSDT")] = 1;
    books[StaticString<8>("ETHUSDT")] = 2;
    books[StaticString<8>("BTCUSDT")] = 3;

    EXPECT_EQ(books.size(), 2u);
    EXPECT_EQ(books.at(StaticString<8>("BTCUSDT")), 3);
    EXPECT_EQ(books.at(StaticString<8>("ETHUSDT")), 2);

    const std::unordered_set<StaticString<8>> symbols{"BTC", "ETH", "BTC"};
    EXPECT_EQ(symbols.size(), 2u);
    EXPECT_EQ(symbols.count(StaticString<8>("BTC")), 1u);
}

TEST(StaticString, SupportsSingleCharacterCapacity) {
    StaticString<1> flag;
    EXPECT_TRUE(flag.empty());
    EXPECT_TRUE(flag.push_back('Y'));
    EXPECT_TRUE(flag.full());
    EXPECT_FALSE(flag.push_back('N'));
    EXPECT_EQ(flag.view(), "Y");
}

TEST(StaticString, SupportsMaximumCapacity) {
    const std::string source(255, 'x');
    StaticString<255> big = *StaticString<255>::from(source);
    EXPECT_EQ(big.size(), 255u);
    EXPECT_TRUE(big.full());
    EXPECT_EQ(big.view(), source);
    EXPECT_FALSE(big.push_back('y'));

    ASSERT_TRUE(big.pop_back());
    EXPECT_EQ(big.size(), 254u);
    EXPECT_TRUE(big.push_back('y'));
    EXPECT_TRUE(big.ends_with("xy"));
}
