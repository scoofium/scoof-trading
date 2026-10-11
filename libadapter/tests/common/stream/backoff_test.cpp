#include <gtest/gtest.h>

#include <chrono>
#include <vector>

#include "adapter/common/stream/Backoff.h"

namespace {
    using scoof::adapter::Backoff;
    using namespace std::chrono_literals;
}

TEST(BackoffTest, DoublesUpToTheMaximum) {
    Backoff backoff({.initial = 500ms, .max = 3s, .jitter = 0.0});
    std::vector<std::chrono::milliseconds> delays;
    for (int i = 0; i < 6; ++i) {
        delays.push_back(backoff.next());
    }
    EXPECT_EQ(delays, (std::vector<std::chrono::milliseconds>{500ms, 1000ms, 2000ms, 3000ms, 3000ms, 3000ms}));
    EXPECT_EQ(backoff.attempts(), 6u);
}

TEST(BackoffTest, ResetStartsOver) {
    Backoff backoff({.initial = 100ms, .max = 1s, .jitter = 0.0});
    static_cast<void>(backoff.next());
    static_cast<void>(backoff.next());
    backoff.reset();
    EXPECT_EQ(backoff.attempts(), 0u);
    EXPECT_EQ(backoff.next(), 100ms);
}

TEST(BackoffTest, JitterShortensEachDelayWithinItsShare) {
    Backoff backoff({.initial = 1000ms, .max = 8s, .jitter = 0.5}, 42);
    std::chrono::milliseconds base = 1000ms;
    bool varied = false;
    for (int i = 0; i < 50; ++i) {
        const auto delay = backoff.next();
        EXPECT_LE(delay, base);
        EXPECT_GE(delay, base / 2);
        varied = varied || delay != base;
        base = std::min(base * 2, std::chrono::milliseconds(8s));
    }
    EXPECT_TRUE(varied);
}

TEST(BackoffTest, SameSeedSameDelays) {
    Backoff a({}, 7);
    Backoff b({}, 7);
    for (int i = 0; i < 10; ++i) {
        EXPECT_EQ(a.next(), b.next());
    }
}

TEST(BackoffTest, NonsenseOptionsAreMadeSensible) {
    Backoff backoff({.initial = 0ms, .max = -5ms, .jitter = 7.0}, 1);
    for (int i = 0; i < 5; ++i) {
        const auto delay = backoff.next();
        EXPECT_GE(delay, 1ms);
        EXPECT_LE(delay, 1ms);
    }
}

TEST(BackoffTest, AHugeMaximumDoesNotOverflow) {
    Backoff backoff({.initial = 1ms, .max = std::chrono::milliseconds::max(), .jitter = 0.0}, 1);
    auto previous = 0ms;
    for (int i = 0; i < 80; ++i) {
        const auto delay = backoff.next();
        ASSERT_GE(delay, previous) << "attempt " << i;
        previous = delay;
    }
    EXPECT_EQ(previous, std::chrono::milliseconds::max());
}
