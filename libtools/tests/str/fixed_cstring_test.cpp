#include <gtest/gtest.h>

#include <cstdio>
#include <cstring>
#include <sstream>
#include <string>
#include <string_view>
#include <type_traits>
#include <unordered_map>
#include <unordered_set>

#include "tools/str/CString.h"

using scoof::CString;

// The size byte packs in front of the buffer, so a 7 character symbol is one word.
static_assert(sizeof(CString<7>) == 8);
static_assert(sizeof(CString<15>) == 16);
static_assert(sizeof(CString<255>) == 256);
static_assert(alignof(CString<7>) == 1);

static_assert(std::is_trivially_copyable_v<CString<8>>);
static_assert(std::is_trivially_destructible_v<CString<8>>);
static_assert(std::is_nothrow_default_constructible_v<CString<8>>);

// The whole interface must be usable in constant expressions.
static_assert(CString<8>().empty());
static_assert(CString<8>("BTCUSDT").size() == 7);
static_assert(CString<8>::from("ETH")->view() == "ETH");
static_assert(!CString<2>::from("ETH").has_value());
static_assert(CString<2>::truncated("ETH") == "ET");
static_assert(CString<8>("BTC").starts_with("BT"));

// The deduction guide sizes the capacity to the literal.
static_assert(std::is_same_v<decltype(CString("BTCUSDT")), CString<7>>);
static_assert(CString("BTCUSDT").full());

// A literal that does not fit is rejected at compile time rather than truncated.
template<typename T>
concept HoldsSymbol = requires { T("BTCUSDT"); };

static_assert(HoldsSymbol<CString<8>>);
static_assert(HoldsSymbol<CString<7>>);
static_assert(!HoldsSymbol<CString<6>>);

constexpr CString<8> built_at_compile_time() noexcept {
    CString<8> symbol;
    if (!symbol.push_back('B') || !symbol.append("TC") || !symbol.push_back('X')) {
        return CString<8>();
    }

    if (!symbol.pop_back()) {
        return CString<8>();
    }

    return symbol;
}

static_assert(built_at_compile_time() == "BTC");

TEST(CString, DefaultConstructsEmpty) {
    const CString<8> symbol;
    EXPECT_TRUE(symbol.empty());
    EXPECT_FALSE(symbol.full());
    EXPECT_EQ(symbol.size(), 0u);
    EXPECT_EQ(symbol.view(), "");
    EXPECT_EQ(symbol.begin(), symbol.end());
}

TEST(CString, ConstructsFromLiteral) {
    const CString<8> symbol = "BTCUSDT";
    EXPECT_EQ(symbol.size(), 7u);
    EXPECT_EQ(symbol.view(), "BTCUSDT");
    EXPECT_FALSE(symbol.full());
}

TEST(CString, ConstructsFromLiteralThatExactlyFills) {
    const CString<7> symbol = "BTCUSDT";
    EXPECT_EQ(symbol.size(), 7u);
    EXPECT_TRUE(symbol.full());
    EXPECT_EQ(symbol.view(), "BTCUSDT");
}

TEST(CString, ConstructsFromEmptyLiteral) {
    const CString<8> symbol = "";
    EXPECT_TRUE(symbol.empty());
    EXPECT_EQ(symbol.view(), "");
}

TEST(CString, CapacityIsIndependentOfSize) {
    const CString<8> symbol = "BTC";
    EXPECT_EQ(symbol.capacity(), 8u);
    EXPECT_EQ(symbol.max_size(), 8u);
    EXPECT_EQ(CString<8>::capacity(), 8u);
    EXPECT_EQ(symbol.size(), 3u);
    EXPECT_EQ(symbol.length(), 3u);
}

TEST(CString, FromAcceptsAnythingUpToCapacity) {
    EXPECT_EQ(CString<8>::from("")->size(), 0u);
    EXPECT_EQ(CString<8>::from("BTC")->view(), "BTC");
    EXPECT_EQ(CString<8>::from("BTCUSDTX")->view(), "BTCUSDTX");
    EXPECT_TRUE(CString<8>::from("BTCUSDTX")->full());
}

TEST(CString, FromRejectsOversizedInput) {
    EXPECT_FALSE(CString<8>::from("BTCUSDTXX").has_value());
    EXPECT_FALSE(CString<1>::from("AB").has_value());
    EXPECT_FALSE(CString<255>::from(std::string(256, 'x')).has_value());
    EXPECT_TRUE(CString<255>::from(std::string(255, 'x')).has_value());
}

TEST(CString, FromAcceptsStdStringAndView) {
    const std::string symbol = "BTCUSDT";
    EXPECT_EQ(CString<8>::from(symbol)->view(), "BTCUSDT");
    EXPECT_EQ(CString<8>::from(std::string_view(symbol))->view(), "BTCUSDT");
}

TEST(CString, FromRespectsViewBounds) {
    // Not NUL terminated, and shorter than the buffer it points into.
    const char buffer[] = "BTCUSDT";
    EXPECT_EQ(CString<8>::from(std::string_view(buffer, 3))->view(), "BTC");
    EXPECT_EQ(CString<8>::from(std::string_view(buffer, 3))->size(), 3u);
}

TEST(CString, FromKeepsEmbeddedNulBytes) {
    const CString<8> symbol = *CString<8>::from(std::string_view("A\0B", 3));
    EXPECT_EQ(symbol.size(), 3u);
    EXPECT_EQ(symbol[1], '\0');
    EXPECT_EQ(symbol.view(), std::string_view("A\0B", 3));
    EXPECT_NE(symbol.view(), "A");
}

TEST(CString, TruncatedKeepsTheLeadingCharacters) {
    EXPECT_EQ(CString<3>::truncated("BTCUSDT").view(), "BTC");
    EXPECT_EQ(CString<3>::truncated("BTCUSDT").size(), 3u);
    EXPECT_EQ(CString<8>::truncated("BTC").view(), "BTC");
    EXPECT_EQ(CString<8>::truncated("").view(), "");
    EXPECT_EQ(CString<1>::truncated("BTC").view(), "B");
}

TEST(CString, ConvertsToStringViewImplicitly) {
    const CString<8> symbol = "BTC";
    const std::string_view view = symbol;
    EXPECT_EQ(view, "BTC");
    EXPECT_EQ(view.data(), symbol.data());

    const std::string copy(symbol);
    EXPECT_EQ(copy, "BTC");
}

TEST(CString, ExposesElementsByIndex) {
    const CString<8> symbol = "BTC";
    EXPECT_EQ(symbol[0], 'B');
    EXPECT_EQ(symbol[2], 'C');
    EXPECT_EQ(symbol.front(), 'B');
    EXPECT_EQ(symbol.back(), 'C');
}

TEST(CString, AtChecksBounds) {
    const CString<8> symbol = "BTC";
    EXPECT_EQ(symbol.at(0), 'B');
    EXPECT_EQ(symbol.at(2), 'C');
    // Inside the buffer but past the size, so still out of range.
    EXPECT_FALSE(symbol.at(3).has_value());
    EXPECT_FALSE(symbol.at(8).has_value());
    EXPECT_FALSE(symbol.at(1000).has_value());
    EXPECT_FALSE(CString<8>().at(0).has_value());
}

TEST(CString, IndexIsWritable) {
    CString<8> symbol = "BTC";
    symbol[0] = 'E';
    EXPECT_EQ(symbol.view(), "ETC");
    EXPECT_EQ(symbol.size(), 3u);
}

TEST(CString, IteratesOverTheValueOnly) {
    const CString<8> symbol = "BTC";
    EXPECT_EQ(std::string(symbol.begin(), symbol.end()), "BTC");
    EXPECT_EQ(symbol.end() - symbol.begin(), 3);
    EXPECT_EQ(symbol.cend() - symbol.cbegin(), 3);

    std::string collected;
    for (const char letter : symbol) {
        collected.push_back(letter);
    }

    EXPECT_EQ(collected, "BTC");
}

TEST(CString, MutableIteratorsWriteInPlace) {
    CString<8> symbol = "btc";
    for (char& letter : symbol) {
        letter = static_cast<char>(letter - ('a' - 'A'));
    }

    EXPECT_EQ(symbol.view(), "BTC");
}

TEST(CString, MatchesPrefixesSuffixesAndSubstrings) {
    const CString<8> symbol = "BTCUSDT";
    EXPECT_TRUE(symbol.starts_with("BTC"));
    EXPECT_TRUE(symbol.starts_with(""));
    EXPECT_FALSE(symbol.starts_with("ETH"));
    EXPECT_FALSE(symbol.starts_with("BTCUSDTX"));
    EXPECT_TRUE(symbol.ends_with("USDT"));
    EXPECT_FALSE(symbol.ends_with("BTC"));
    EXPECT_TRUE(symbol.contains("CUS"));
    EXPECT_FALSE(symbol.contains("XYZ"));
}

TEST(CString, PushBackFillsUpToCapacity) {
    CString<3> symbol;
    EXPECT_TRUE(symbol.push_back('B'));
    EXPECT_TRUE(symbol.push_back('T'));
    EXPECT_TRUE(symbol.push_back('C'));
    EXPECT_TRUE(symbol.full());
    EXPECT_EQ(symbol.view(), "BTC");

    EXPECT_FALSE(symbol.push_back('X'));
    EXPECT_EQ(symbol.view(), "BTC");
    EXPECT_EQ(symbol.size(), 3u);
}

TEST(CString, PopBackShrinksAndStopsAtEmpty) {
    CString<8> symbol = "BTC";
    EXPECT_TRUE(symbol.pop_back());
    EXPECT_EQ(symbol.view(), "BT");
    EXPECT_TRUE(symbol.pop_back());
    EXPECT_TRUE(symbol.pop_back());
    EXPECT_TRUE(symbol.empty());
    EXPECT_FALSE(symbol.pop_back());
    EXPECT_EQ(symbol.size(), 0u);
}

TEST(CString, AppendConcatenates) {
    CString<8> symbol = "BTC";
    EXPECT_TRUE(symbol.append("USD"));
    EXPECT_EQ(symbol.view(), "BTCUSD");
    EXPECT_TRUE(symbol.append("T"));
    EXPECT_EQ(symbol.view(), "BTCUSDT");
    EXPECT_TRUE(symbol.append(""));
    EXPECT_EQ(symbol.view(), "BTCUSDT");
}

TEST(CString, AppendIsAllOrNothing) {
    CString<8> symbol = "BTCUSD";
    EXPECT_FALSE(symbol.append("TXY"));
    EXPECT_EQ(symbol.view(), "BTCUSD");
    EXPECT_EQ(symbol.size(), 6u);

    // Exactly filling the remaining room still succeeds.
    EXPECT_TRUE(symbol.append("TX"));
    EXPECT_TRUE(symbol.full());
    EXPECT_FALSE(symbol.append("Y"));
    EXPECT_EQ(symbol.view(), "BTCUSDTX");
}

TEST(CString, AppendAcceptsAnotherFixedCString) {
    CString<8> symbol = "BTC";
    const CString<4> quote = "USDT";
    EXPECT_TRUE(symbol.append(quote));
    EXPECT_EQ(symbol.view(), "BTCUSDT");
}

TEST(CString, AssignReplacesTheWholeValue) {
    CString<8> symbol = "BTCUSDT";
    EXPECT_TRUE(symbol.assign("ETH"));
    EXPECT_EQ(symbol.view(), "ETH");
    EXPECT_EQ(symbol.size(), 3u);

    EXPECT_TRUE(symbol.assign(""));
    EXPECT_TRUE(symbol.empty());
}

TEST(CString, AssignLeavesTheValueIntactWhenItDoesNotFit) {
    CString<8> symbol = "BTC";
    EXPECT_FALSE(symbol.assign("BTCUSDTXY"));
    EXPECT_EQ(symbol.view(), "BTC");
}

TEST(CString, ClearEmptiesTheString) {
    CString<8> symbol = "BTCUSDT";
    symbol.clear();
    EXPECT_TRUE(symbol.empty());
    EXPECT_EQ(symbol.size(), 0u);
    EXPECT_EQ(symbol.view(), "");
    EXPECT_TRUE(symbol.push_back('E'));
    EXPECT_EQ(symbol.view(), "E");
}

TEST(CString, ResizeOnlyShrinks) {
    CString<8> symbol = "BTCUSDT";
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

TEST(CString, CopiesAreIndependent) {
    CString<8> original = "BTC";
    CString<8> copy = original;
    EXPECT_EQ(copy, original);

    ASSERT_TRUE(copy.append("USDT"));
    EXPECT_EQ(copy.view(), "BTCUSDT");
    EXPECT_EQ(original.view(), "BTC");

    original = copy;
    EXPECT_EQ(original.view(), "BTCUSDT");
}

TEST(CString, ComparesWithSameCapacity) {
    const CString<8> btc = "BTC";
    const CString<8> same = "BTC";
    const CString<8> eth = "ETH";

    EXPECT_EQ(btc, same);
    EXPECT_NE(btc, eth);
    EXPECT_LT(btc, eth);
    EXPECT_GT(eth, btc);
    EXPECT_LE(btc, same);
    EXPECT_GE(btc, same);
}

TEST(CString, ComparesAcrossCapacities) {
    const CString<4> narrow = "BTC";
    const CString<32> wide = "BTC";
    const CString<32> longer = "BTCUSDT";

    EXPECT_EQ(narrow, wide);
    EXPECT_EQ(wide, narrow);
    EXPECT_NE(narrow, longer);
    // A prefix orders before the longer string it prefixes.
    EXPECT_LT(narrow, longer);
    EXPECT_GT(longer, narrow);
}

TEST(CString, ComparesWithStandardStringTypes) {
    const CString<8> symbol = "BTC";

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

TEST(CString, OrdersLexicographically) {
    EXPECT_TRUE(CString<8>("") < CString<8>("A"));
    EXPECT_TRUE(CString<8>("A") < CString<8>("AA"));
    EXPECT_TRUE(CString<8>("AA") < CString<8>("AB"));
    // Comparison is by unsigned-free char order, exactly like std::string_view.
    EXPECT_EQ(CString<8>("AB") <=> CString<8>("AB"), std::strong_ordering::equal);
    EXPECT_EQ(CString<8>("AB") <=> std::string_view("AC"), std::strong_ordering::less);
}

TEST(CString, HashesLikeStringHashOfTheEquivalentView) {
    const CString<8> symbol = "BTCUSDT";
    const std::hash<CString<8>> hasher;
    const scoof::details::StringHash string_hash;

    EXPECT_EQ(hasher(symbol), string_hash(std::string_view("BTCUSDT")));
    EXPECT_EQ(hasher(symbol), std::hash<CString<16>>{}(CString<16>("BTCUSDT")));
    EXPECT_EQ(hasher(CString<8>()), string_hash(std::string_view()));
}

TEST(CString, WorksAsAnUnorderedKey) {
    std::unordered_map<CString<8>, int> books;
    books[CString<8>("BTCUSDT")] = 1;
    books[CString<8>("ETHUSDT")] = 2;
    books[CString<8>("BTCUSDT")] = 3;

    EXPECT_EQ(books.size(), 2u);
    EXPECT_EQ(books.at(CString<8>("BTCUSDT")), 3);
    EXPECT_EQ(books.at(CString<8>("ETHUSDT")), 2);

    const std::unordered_set<CString<8>> symbols{"BTC", "ETH", "BTC"};
    EXPECT_EQ(symbols.size(), 2u);
    EXPECT_EQ(symbols.count(CString<8>("BTC")), 1u);
}

TEST(CString, SupportsSingleCharacterCapacity) {
    CString<1> flag;
    EXPECT_TRUE(flag.empty());
    EXPECT_TRUE(flag.push_back('Y'));
    EXPECT_TRUE(flag.full());
    EXPECT_FALSE(flag.push_back('N'));
    EXPECT_EQ(flag.view(), "Y");
}

TEST(CString, SupportsMaximumCapacity) {
    const std::string source(255, 'x');
    CString<255> big = *CString<255>::from(source);
    EXPECT_EQ(big.size(), 255u);
    EXPECT_TRUE(big.full());
    EXPECT_EQ(big.view(), source);
    EXPECT_FALSE(big.push_back('y'));

    ASSERT_TRUE(big.pop_back());
    EXPECT_EQ(big.size(), 254u);
    EXPECT_TRUE(big.push_back('y'));
    EXPECT_TRUE(big.ends_with("xy"));
}

// ---- Review fixes -------------------------------------------------------------------------------

// Sizes are stored in a byte but returned wide, so they print as numbers rather than characters.
static_assert(std::is_same_v<decltype(CString<8>().size()), std::size_t>);
static_assert(std::is_same_v<decltype(CString<8>::capacity()), std::size_t>);
static_assert(std::is_same_v<CString<8>::size_type, std::size_t>);
static_assert(sizeof(CString<8>) == 9); // still one byte of size

// A char array converts as a C string, at compile time too.
static_assert(CString<8>("A\0B").size() == 1);

TEST(CString, CharBufferConvertsUpToItsNul) {
    char buffer[16];
    std::snprintf(buffer, sizeof(buffer), "%s", "BTC");
    const CString<15> symbol = buffer;
    EXPECT_EQ(symbol.size(), 3u);
    EXPECT_EQ(symbol, "BTC");
}

TEST(CString, SizePrintsAsANumber) {
    std::ostringstream out;
    out << CString<8>("BTC").size() << ' ' << CString<65>::capacity();
    EXPECT_EQ(out.str(), "3 65");
}

TEST(CString, LongAppendsCopyEveryCharacter) {
    std::string text(255, '\0');
    for (std::size_t i = 0; i < text.size(); ++i) {
        text[i] = static_cast<char>('a' + i % 26);
    }
    auto whole = CString<255>::from_unchecked(text);
    EXPECT_EQ(whole.view(), text);

    CString<255> pieces;
    ASSERT_TRUE(pieces.append(std::string_view(text).substr(0, 100)));
    ASSERT_TRUE(pieces.append(std::string_view(text).substr(100)));
    EXPECT_EQ(pieces, whole);
    EXPECT_FALSE(pieces.append("x"));
}
