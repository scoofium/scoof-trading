#include <gtest/gtest.h>

#include <charconv>
#include <cstdint>
#include <string>
#include <thread>
#include <vector>

#include "output/details/SpscRing.h"

using scoof::output::details::SpscRing;

namespace {
    std::vector<std::string> drained(SpscRing& ring) {
        std::vector<std::string> out;
        ring.drain([&](const std::string_view record) { out.emplace_back(record); });
        return out;
    }
}

TEST(SpscRingTest, RecordsComeOutInOrder) {
    SpscRing ring(256);
    EXPECT_TRUE(ring.empty());
    ASSERT_TRUE(ring.push("one"));
    ASSERT_TRUE(ring.push(""));
    ASSERT_TRUE(ring.push("three"));
    EXPECT_FALSE(ring.empty());
    EXPECT_EQ(drained(ring), (std::vector<std::string>{"one", "", "three"}));
    EXPECT_TRUE(ring.empty());
    EXPECT_TRUE(drained(ring).empty());
}

TEST(SpscRingTest, WrapsAroundWithRecordsOfEverySize) {
    SpscRing ring(256);
    std::size_t next = 0;
    std::size_t expected = 0;
    for (int round = 0; round < 2000; ++round) {
        // Pushes a few records of varied sizes, then drains them: many trips round the buffer.
        for (int i = 0; i < 3; ++i) {
            const std::string record(next % 41, static_cast<char>('a' + next % 26));
            if (!ring.push(record)) {
                break;
            }
            ++next;
        }
        ring.drain([&](const std::string_view record) {
            ASSERT_EQ(record.size(), expected % 41);
            if (!record.empty()) {
                ASSERT_EQ(record.front(), static_cast<char>('a' + expected % 26));
            }
            ++expected;
        });
    }
    EXPECT_EQ(expected, next);
    EXPECT_GT(next, 4000u);
}

TEST(SpscRingTest, FullRingRefusesUntilDrained) {
    SpscRing ring(64);
    int pushed = 0;
    while (ring.push("0123456789")) {
        ++pushed;
    }
    EXPECT_GT(pushed, 0);
    EXPECT_FALSE(ring.push("x"));
    EXPECT_EQ(drained(ring).size(), static_cast<std::size_t>(pushed));
    EXPECT_TRUE(ring.push("x"));
}

TEST(SpscRingTest, RecordsUpToHalfTheRingFit) {
    SpscRing ring(100); // made 128
    EXPECT_EQ(ring.max_record(), 60u);
    EXPECT_EQ(SpscRing::max_record_for(100), 60u);
    EXPECT_TRUE(ring.push(std::string(60, 'x')));
    EXPECT_FALSE(ring.push(std::string(61, 'x')));
    EXPECT_EQ(drained(ring).front().size(), 60u);
}

TEST(SpscRingTest, TwoThreadsPassAMillionRecordsIntact) {
    SpscRing ring(1 << 12); // small, to wrap and fill often
    constexpr std::uint64_t COUNT = 1'000'000;
    std::thread producer([&] {
        char text[24];
        for (std::uint64_t i = 0; i < COUNT; ++i) {
            const auto end = std::to_chars(text, text + sizeof(text), i).ptr;
            const std::string_view record(text, static_cast<std::size_t>(end - text));
            while (!ring.push(record)) {
                std::this_thread::yield();
            }
        }
    });
    std::uint64_t expected = 0;
    bool intact = true;
    while (expected < COUNT) {
        ring.drain([&](const std::string_view record) {
            std::uint64_t value = 0;
            std::from_chars(record.data(), record.data() + record.size(), value);
            intact = intact && value == expected;
            ++expected;
        });
    }
    producer.join();
    EXPECT_TRUE(intact);
    EXPECT_EQ(expected, COUNT);
}
