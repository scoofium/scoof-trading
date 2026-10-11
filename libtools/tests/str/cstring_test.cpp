// Tests for the immutable CString<>, and for mixing it with fixed CStrings. The fixed kind on its
// own is covered by fixed_cstring_test.cpp.

#include <gtest/gtest.h>

#include <cstdio>
#include <cstring>
#include <format>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <type_traits>
#include <unordered_set>
#include <utility>
#include <vector>

#include "tools/Config.h"
#include "tools/str/CString.h"

using scoof::CString;
using scoof::DYN_SIZE;
using namespace std::string_view_literals;

namespace {
    // The longest string stored inline, and the shortest stored on the heap.
    constexpr std::string_view INLINE_MAX = "fourteen-chars";
    constexpr std::string_view HEAP_MIN = "fifteen-chars!!";
    static_assert(INLINE_MAX.size() == 14 && HEAP_MIN.size() == 15);

    // Out of line, so the compiler does not reject the self-move a test makes on purpose.
    SCOOF_NOINLINE void move_assign(CString<>& target, CString<>& source) {
        target = std::move(source);
    }

    std::string long_text(const std::size_t size) {
        std::string text(size, '\0');
        for (std::size_t i = 0; i < size; ++i) {
            text[i] = static_cast<char>('a' + i % 26);
        }
        return text;
    }
}

// ---- Type properties ----------------------------------------------------------------------------

static_assert(std::is_same_v<CString<>, CString<DYN_SIZE>>);
static_assert(sizeof(CString<>) == 16);
static_assert(std::is_nothrow_default_constructible_v<CString<>>);
static_assert(std::is_nothrow_copy_constructible_v<CString<>>);
static_assert(std::is_nothrow_move_constructible_v<CString<>>);
static_assert(std::is_nothrow_move_assignable_v<CString<>>);
static_assert(!std::is_trivially_copyable_v<CString<>>);

// Immutable: no mutators, and no mutable access to the characters.
template<typename T>
concept Mutable = requires(T s) {
    s.clear();
} || requires(T s) {
    s.push_back('x');
} || requires(T s) {
    s[0] = 'x';
} || requires(T s) {
    *s.begin() = 'x';
};
static_assert(!Mutable<CString<>>);
static_assert(Mutable<CString<8>>);

// A literal converts implicitly; any other text, which may need an allocation, only explicitly.
static_assert(std::is_convertible_v<const char (&)[4], CString<>>);
static_assert(!std::is_convertible_v<std::string_view, CString<>>);
static_assert(std::is_constructible_v<CString<>, std::string_view>);
static_assert(std::is_constructible_v<CString<>, const std::string&>);

// The deduction guides keep literals of up to 255 characters inline, and make longer ones immutable.
static_assert(std::is_same_v<decltype(CString("BTCUSDT")), CString<7>>);
template<std::size_t N>
using DeducedFromLiteral = decltype(CString(std::declval<const char (&)[N]>()));
static_assert(std::is_same_v<DeducedFromLiteral<256>, CString<255>>); // 255 characters and the NUL
static_assert(std::is_same_v<DeducedFromLiteral<257>, CString<>>);

// ---- Contents -----------------------------------------------------------------------------------

TEST(CString, DefaultIsEmptyAndTerminated) {
    const CString s;
    EXPECT_TRUE(s.empty());
    EXPECT_EQ(s.size(), 0u);
    EXPECT_STREQ(s.c_str(), "");
    EXPECT_EQ(s.begin(), s.end());
}

TEST(CString, HoldsTextOfEveryLengthAroundTheInlineLimit) {
    for (const std::size_t size: {0u, 1u, 13u, 14u, 15u, 16u, 100u, 4096u}) {
        const auto text = long_text(size);
        const CString<> s(text);
        EXPECT_EQ(s.size(), size);
        EXPECT_EQ(s.length(), size);
        EXPECT_EQ(s.view(), text);
        EXPECT_EQ(std::string(s.begin(), s.end()), text);
        EXPECT_EQ(s.c_str()[size], '\0') << size;
        EXPECT_EQ(std::strlen(s.c_str()), size);
    }
}

TEST(CString, KeepsEmbeddedNulCharacters) {
    for (const auto text: {"a\0b"sv, "with a NUL \0 past the inline limit"sv}) {
        const CString<> s(text);
        EXPECT_EQ(s.size(), text.size());
        EXPECT_EQ(s.view(), text);
    }
}

TEST(CString, ElementAccess) {
    const CString<> s("BTCUSDT-PERPETUAL");
    EXPECT_EQ(s[0], 'B');
    EXPECT_EQ(s.front(), 'B');
    EXPECT_EQ(s.back(), 'L');
    EXPECT_EQ(s.at(3), 'U');
    EXPECT_EQ(s.at(s.size()), std::nullopt);
    EXPECT_TRUE(s.starts_with("BTC"));
    EXPECT_TRUE(s.ends_with("PERPETUAL"));
    EXPECT_TRUE(s.contains("USDT"));
    EXPECT_FALSE(s.contains("ETH"));
}

TEST(CString, ConstructsFromLiteralsStringsAndViews) {
    const CString<> from_literal = "BTCUSDT";
    const std::string text = "ETHUSDT";
    const CString<> from_string(text);
    const CString<> from_view(std::string_view("SOLUSDT"));
    EXPECT_EQ(from_literal, "BTCUSDT");
    EXPECT_EQ(from_string, "ETHUSDT");
    EXPECT_EQ(from_view, "SOLUSDT");
}

// ---- Copies share, moves steal ------------------------------------------------------------------

TEST(CString, CopiesOfALongStringShareOneBlock) {
    const CString<> original(HEAP_MIN);
    const CString<> copy = original; // NOLINT(performance-unnecessary-copy-initialization)
    EXPECT_TRUE(copy.shares_storage_with(original));
    EXPECT_EQ(copy.data(), original.data());
    EXPECT_EQ(copy, original);
}

TEST(CString, CopiesOfAShortStringAreIndependent) {
    const CString<> original(INLINE_MAX);
    const CString<> copy = original; // NOLINT(performance-unnecessary-copy-initialization)
    EXPECT_FALSE(copy.shares_storage_with(original));
    EXPECT_NE(copy.data(), original.data());
    EXPECT_EQ(copy, original);
}

TEST(CString, EqualStringsBuiltSeparatelyDoNotShare) {
    const CString<> a(HEAP_MIN);
    const CString<> b(HEAP_MIN);
    EXPECT_FALSE(a.shares_storage_with(b));
    EXPECT_EQ(a, b);
}

TEST(CString, CopyOutlivesTheOriginal) {
    std::optional<CString<>> original(std::in_place, long_text(1000));
    const CString<> copy = *original;
    original.reset();
    EXPECT_EQ(copy.view(), long_text(1000));
}

TEST(CString, MoveLeavesTheSourceEmpty) {
    for (const auto text: {INLINE_MAX, HEAP_MIN}) {
        CString<> source(text);
        const char* const data = source.data();
        const CString<> target = std::move(source);
        EXPECT_EQ(target, text);
        if (text.size() > INLINE_MAX.size()) {
            EXPECT_EQ(target.data(), data); // the block itself moved, not its characters
        }
        EXPECT_TRUE(source.empty()); // NOLINT(bugprone-use-after-move): documented state
        EXPECT_STREQ(source.c_str(), "");
    }
}

TEST(CString, AssignmentReleasesTheOldValue) {
    // Every combination of short and long, on both sides; ASan reports a leak or a double free.
    const CString<> values[] = {CString<>(INLINE_MAX), CString<>(HEAP_MIN), CString<>(long_text(500))};
    for (const auto& from: values) {
        for (const auto& to: values) {
            CString<> copied(to);
            copied = from;
            EXPECT_EQ(copied, from);

            CString<> moved(to);
            CString<> temp(from);
            moved = std::move(temp);
            EXPECT_EQ(moved, from);
        }
    }
}

TEST(CString, SelfAssignmentKeepsTheValue) {
    CString<> s(long_text(100));
    const auto& alias = s;
    s = alias;
    EXPECT_EQ(s.view(), long_text(100));
    move_assign(s, s);
    EXPECT_EQ(s.view(), long_text(100));
}

TEST(CString, AssigningASharedBlockToAnotherHolderKeepsItAlive) {
    CString<> a(long_text(200));
    CString<> b = a;
    a = b; // a and b already share; a must not free the block before retaining it
    b = CString<>();
    EXPECT_EQ(a.view(), long_text(200));
}

TEST(CString, CopiesMayBeMadeAndDroppedOnManyThreads) {
    const CString<> shared(long_text(64));
    std::vector<std::jthread> threads;
    for (int t = 0; t < 8; ++t) {
        threads.emplace_back([&shared] {
            for (int i = 0; i < 20'000; ++i) {
                const CString<> copy = shared;
                CString<> moved = copy;
                moved = CString<>();
                ASSERT_EQ(copy.size(), 64u);
            }
        });
    }
    threads.clear();
    EXPECT_EQ(shared.view(), long_text(64));
}

// ---- Comparison, hashing, formatting ------------------------------------------------------------

TEST(CString, ComparesWithFixedCStringsAndViews) {
    const CString<> dynamic("BTCUSDT");
    const CString<8> fixed("BTCUSDT");
    const CString<3> shorter("BTC");
    const std::string text = "BTCUSDT";

    EXPECT_EQ(dynamic, fixed);
    EXPECT_EQ(fixed, dynamic);
    EXPECT_EQ(dynamic, text);
    EXPECT_EQ(text, dynamic);
    EXPECT_EQ(dynamic, "BTCUSDT");
    EXPECT_EQ("BTCUSDT", dynamic);
    EXPECT_NE(dynamic, shorter);
    EXPECT_GT(dynamic, shorter);
    EXPECT_LT(shorter, dynamic);
    EXPECT_LT(CString<>("ETH"), CString<>("ETHUSDT-LONG-SYMBOL"));
}

TEST(CString, ConvertsBetweenKinds) {
    const CString<8> fixed("BTCUSDT");
    const CString<> dynamic(fixed);
    EXPECT_EQ(dynamic, fixed);

    EXPECT_EQ(CString<8>::from(CString<>("ETHUSDT")), "ETHUSDT");
    EXPECT_FALSE(CString<4>::from(CString<>("ETHUSDT")).has_value());
}

TEST(CString, HashesLikeStringHashOfItsView) {
    const scoof::details::StringHash view_hash;
    EXPECT_EQ(std::hash<CString<>>{}(CString<>("BTCUSDT")), view_hash("BTCUSDT"));
    EXPECT_EQ(std::hash<CString<>>{}(CString<>(HEAP_MIN)), view_hash(HEAP_MIN));
    EXPECT_EQ(std::hash<CString<8>>{}(CString<8>("BTCUSDT")), std::hash<CString<>>{}(CString<>("BTCUSDT")));

    std::unordered_set<CString<>> set{CString<>("BTCUSDT"), CString<>(HEAP_MIN)};
    EXPECT_TRUE(set.contains(CString<>("BTCUSDT")));
    EXPECT_TRUE(set.contains(CString<>(HEAP_MIN)));
    EXPECT_FALSE(set.contains(CString<>("ETHUSDT")));
}

TEST(CString, Formats) {
    EXPECT_EQ(std::format("[{}]", CString<>("BTCUSDT")), "[BTCUSDT]");
    EXPECT_EQ(std::format("[{:>9}]", CString<8>("BTC")), "[      BTC]");
    EXPECT_EQ(std::format("{}", CString<>(long_text(30))), long_text(30));
}

// ---- Review fixes -------------------------------------------------------------------------------

// "" has no fixed capacity to deduce (CString<0> cannot exist), so it is the immutable kind.
static_assert(std::is_same_v<decltype(CString("")), CString<>>);

// Formattable as std::formattable requires, so CStrings format inside ranges too.
static_assert(std::formattable<CString<>, char>);
static_assert(std::formattable<CString<8>, char>);

TEST(CString, EmptyLiteralDeducesTheImmutableKind) {
    const CString empty("");
    EXPECT_TRUE(empty.empty());
    EXPECT_STREQ(empty.c_str(), "");
}

TEST(CString, CharBufferConvertsUpToItsNul) {
    char buffer[64];
    std::snprintf(buffer, sizeof(buffer), "%s", "BTCUSDT-PERPETUAL");
    const CString<> symbol = buffer;
    EXPECT_EQ(symbol.size(), 17u);
    EXPECT_EQ(symbol, "BTCUSDT-PERPETUAL");
}

TEST(CString, FormatsInsideRanges) {
    EXPECT_EQ(std::format("{}", std::vector<CString<>>{CString<>("BTC"), CString<>(HEAP_MIN)}), R"(["BTC", "fifteen-chars!!"])");
    EXPECT_EQ(std::format("{}", std::vector<CString<8>>{"BTC", "ETH"}), R"(["BTC", "ETH"])");
}

TEST(CString, SizeOfALongStringIsKeptByEveryHolder) {
    const CString<> original(long_text(5000));
    const CString<> copy = original;
    EXPECT_EQ(original.size(), 5000u);
    EXPECT_EQ(copy.size(), 5000u);
    EXPECT_EQ(CString<>::max_size(), 0xffff'ffffu);
}

TEST(CString, CopiesSharingABlockCompareEqual) {
    const CString<> a(long_text(1000));
    const CString<> b = a;
    ASSERT_TRUE(a.shares_storage_with(b));
    EXPECT_EQ(a, b);
    EXPECT_FALSE(a != b);
    EXPECT_NE(a, CString<>(long_text(999)));
}

TEST(CString, HashSetsCacheTheHashLikeForStdString) {
    // Checked through libstdc++'s own trait, since the gain shows only in timings.
#ifdef __GLIBCXX__
    static_assert(!std::__is_fast_hash<std::hash<CString<>>>::value);
    static_assert(!std::__is_fast_hash<std::hash<CString<8>>>::value);
#endif
    std::unordered_set<CString<>> set;
    for (int i = 0; i < 1000; ++i) {
        set.emplace(long_text(static_cast<std::size_t>(i % 40)) + std::to_string(i));
    }
    EXPECT_EQ(set.size(), 1000u);
    EXPECT_TRUE(set.contains(CString<>(long_text(5) + "5")));
}
