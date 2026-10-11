// Tests for scoof::hash_bytes and scoof::StringHash: that every input bit matters, that the hash
// spreads keys evenly, and that StringHash finds CString keys by any string-like value.

#include <gtest/gtest.h>

#include <bit>
#include <cmath>
#include <cstdint>
#include <functional>
#include <random>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "tools/str/CString.h"
#include "tools/str/details/StringHash.h"

using scoof::CString;
using scoof::details::StringHash;
using scoof::details::hash_bytes;

namespace {
    std::string random_bytes(std::mt19937_64& rng, const std::size_t size) {
        std::string text(size, '\0');
        for (auto& c: text) {
            c = static_cast<char>(rng());
        }
        return text;
    }
}

TEST(StringHash, EveryBitOfEveryLengthMatters) {
    // Across the inline-read sizes (0-3, 4-16), the 16-byte loop and the 48-byte loop.
    std::mt19937_64 rng(1);
    for (std::size_t size = 1; size <= 130; ++size) {
        const auto text = random_bytes(rng, size);
        const auto base = hash_bytes(text);
        for (std::size_t i = 0; i < size; ++i) {
            for (int bit = 0; bit < 8; ++bit) {
                auto changed = text;
                changed[i] = static_cast<char>(changed[i] ^ (1 << bit));
                ASSERT_NE(hash_bytes(changed), base) << "size " << size << ", byte " << i << ", bit " << bit;
            }
        }
    }
}

TEST(StringHash, LengthMatters) {
    // Zero bytes of different lengths read the same, so only the length tells them apart.
    std::unordered_set<std::uint64_t> hashes;
    for (std::size_t size = 0; size <= 64; ++size) {
        EXPECT_TRUE(hashes.insert(hash_bytes(std::string(size, '\0'))).second) << size;
    }
}

TEST(StringHash, SeedChangesTheHash) {
    EXPECT_NE(hash_bytes("BTCUSDT", 0), hash_bytes("BTCUSDT", 1));
    EXPECT_EQ(hash_bytes("BTCUSDT", 7), hash_bytes("BTCUSDT", 7));
}

TEST(StringHash, OneBitFlipChangesHalfTheOutput) {
    std::mt19937_64 rng(2);
    for (const std::size_t size: {3u, 8u, 16u, 17u, 48u, 49u, 100u}) {
        std::vector<int> flips(64, 0);
        constexpr int trials = 4000;
        double total = 0;
        for (int t = 0; t < trials; ++t) {
            auto text = random_bytes(rng, size);
            const auto base = hash_bytes(text);
            const auto bit = rng() % (size * 8);
            text[bit / 8] = static_cast<char>(text[bit / 8] ^ (1 << (bit % 8)));
            const auto diff = base ^ hash_bytes(text);
            total += std::popcount(diff);
            for (int o = 0; o < 64; ++o) {
                flips[o] += static_cast<int>((diff >> o) & 1);
            }
        }
        EXPECT_NEAR(total / trials, 32.0, 0.5) << "size " << size;
        for (int o = 0; o < 64; ++o) {
            // 4000 fair coin flips stay within 0.5 +- 0.04 with overwhelming probability.
            EXPECT_NEAR(flips[o] / double(trials), 0.5, 0.04) << "size " << size << ", output bit " << o;
        }
    }
}

TEST(StringHash, SymbolLikeKeysDoNotCollideAndSpreadEvenly) {
    constexpr int buckets = 1 << 16;
    std::vector<int> counts(buckets, 0);
    std::unordered_set<std::uint64_t> seen;
    int keys = 0;
    for (int i = 0; i < 200'000; ++i) {
        for (const auto& key: {"SYM" + std::to_string(i), "BTCUSDT-" + std::to_string(i) + "-PERP"}) {
            const auto hash = hash_bytes(key);
            EXPECT_TRUE(seen.insert(hash).second) << key;
            ++counts[hash & (buckets - 1)];
            ++keys;
        }
    }
    // Chi-square over the low 16 bits, which pick hash table buckets: about `buckets` when even,
    // with a standard deviation of sqrt(2 * buckets) = 362.
    const double expected = keys / double(buckets);
    double chi_square = 0;
    for (const int count: counts) {
        chi_square += (count - expected) * (count - expected) / expected;
    }
    EXPECT_NEAR(chi_square, buckets, 6 * 362);
}

TEST(StringHash, PortableMultiplyMatchesTheWideOne) {
    // The fallback used without a 128-bit type or _umul128, checked against the fast path here.
    std::mt19937_64 rng(3);
    std::vector<std::pair<std::uint64_t, std::uint64_t>> cases = {{0, 0}, {~0ull, ~0ull}, {~0ull, 1}, {1ull << 63, 2}, {0xffffffffull, 0xffffffffull}};
    for (int i = 0; i < 10'000; ++i) {
        cases.emplace_back(rng(), rng());
    }
    for (const auto& [a, b]: cases) {
        auto wide_a = a, wide_b = b;
        scoof::details::multiply(wide_a, wide_b);
        auto portable_a = a, portable_b = b;
        scoof::details::multiply_portable(portable_a, portable_b);
        ASSERT_EQ(portable_a, wide_a) << a << " * " << b;
        ASSERT_EQ(portable_b, wide_b) << a << " * " << b;
    }
}

TEST(StringHash, HashesStringLikeValuesAlike) {
    const StringHash hash;
    const auto expected = hash(std::string_view("BTCUSDT"));
    EXPECT_EQ(hash(std::string("BTCUSDT")), expected);
    EXPECT_EQ(hash("BTCUSDT"), expected);
    EXPECT_EQ(hash(CString<8>("BTCUSDT")), expected);
    EXPECT_EQ(hash(CString<>("BTCUSDT")), expected);
    EXPECT_EQ(std::hash<CString<>>{}(CString<>("BTCUSDT")), expected);
}

TEST(StringHash, FindsCStringKeysByAnyStringLikeValue) {
    std::unordered_set<CString<>, StringHash, std::equal_to<>> symbols{CString<>("BTCUSDT"), CString<>("BTCUSDT-PERPETUAL-QUARTERLY")};
    // Found without building a CString: no allocation for the long one.
    EXPECT_TRUE(symbols.contains(std::string_view("BTCUSDT")));
    EXPECT_TRUE(symbols.contains(std::string("BTCUSDT-PERPETUAL-QUARTERLY")));
    EXPECT_FALSE(symbols.contains(std::string_view("ETHUSDT")));

    std::unordered_map<CString<16>, int, StringHash, std::equal_to<>> books{{CString<16>("ETHUSDT"), 7}};
    EXPECT_EQ(books.find(std::string_view("ETHUSDT"))->second, 7);
}
