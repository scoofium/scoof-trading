#include <gtest/gtest.h>

#include <chrono>
#include <functional>
#include <utility>
#include <vector>

#include "engine/time/ManualClock.h"

namespace {
    using scoof::ClockTimer;
    using scoof::ManualClock;
    using namespace std::chrono_literals;
}

TEST(ManualClock, FiresTimersInOrderEachAtItsTime) {
    ManualClock clock(100ms);
    std::vector<std::pair<int, std::chrono::milliseconds>> fired;
    auto late = clock.at(300ms, [&] { fired.emplace_back(3, clock.now().since_epoch()); });
    auto early = clock.at(200ms, [&] { fired.emplace_back(2, clock.now().since_epoch()); });
    auto same = clock.at(200ms, [&] { fired.emplace_back(22, clock.now().since_epoch()); }); // set later: fires later

    clock.advance_to(250ms);
    EXPECT_EQ(fired, (std::vector<std::pair<int, std::chrono::milliseconds>>{{2, 200ms}, {22, 200ms}}));
    EXPECT_EQ(clock.now(), 250ms);
    EXPECT_EQ(clock.pending(), 1u);

    clock.advance_by(100ms);
    EXPECT_EQ(fired.back(), std::make_pair(3, 300ms));
    EXPECT_EQ(clock.now(), 350ms);
}

TEST(ManualClock, CancelledTimersDoNotFire) {
    ManualClock clock;
    int fired = 0;
    auto cancelled = clock.at(10ms, [&] { ++fired; });
    cancelled.cancel();
    {
        auto dropped = clock.at(10ms, [&] { ++fired; });
    }
    ClockTimer replaced = clock.at(10ms, [&] { ++fired; });
    replaced = clock.at(20ms, [&] { fired += 10; }); // the first is cancelled
    clock.advance_to(30ms);
    EXPECT_EQ(fired, 10);
    replaced.cancel(); // after it fired: harmless
    EXPECT_EQ(clock.pending(), 0u);
}

TEST(ManualClock, TimersSetByCallbacksFireIfDue) {
    ManualClock clock;
    std::vector<std::chrono::milliseconds> fired;
    ClockTimer next;
    std::function<void()> tick = [&] {
        fired.push_back(clock.now().since_epoch());
        next = clock.at(clock.now() + 10ms, tick); // replaces itself, from inside its callback
    };
    next = clock.at(10ms, tick);
    clock.advance_to(35ms);
    EXPECT_EQ(fired, (std::vector<std::chrono::milliseconds>{10ms, 20ms, 30ms}));
}

TEST(ManualClock, TimersMayOutliveTheirClock) {
    ClockTimer timer;
    {
        ManualClock clock;
        timer = clock.at(10ms, [] {});
    }
    timer.cancel(); // the clock is gone: nothing to cancel, and no harm
}

TEST(ManualClock, NeverGoesBackNorFiresFromInsideAt) {
    ManualClock clock(100ms);
    int fired = 0;
    auto past = clock.at(50ms, [&] { ++fired; });
    EXPECT_EQ(fired, 0); // not from inside at()
    clock.advance_to(10ms);
    EXPECT_EQ(fired, 1); // due already: fires at the next advance
    EXPECT_EQ(clock.now(), 100ms);
}
