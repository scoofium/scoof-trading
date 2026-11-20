#include <gtest/gtest.h>

#include <chrono>
#include <vector>

#include "connect/io/IOContext.h"
#include "live/node/LoopClock.h"
#include "support/adapter_test_utils.h"

namespace {
    using scoof::adapter::test::run_for;
    using scoof::adapter::test::run_until;
    using scoof::live::LoopClock;
    using namespace std::chrono_literals;
}

TEST(LoopClock, ReadsTheSystemClockUnlessGivenOne) {
    const scoof::io::IOContext context;
    const auto system = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch());
    EXPECT_LE(std::chrono::abs(LoopClock(context).now().since_epoch() - system), 1s);
    EXPECT_EQ(LoopClock(context, [] { return 42ms; }).now(), 42ms);
}

TEST(LoopClock, FiresTimersOnTheLoopAtTheirTime) {
    const scoof::io::IOContext context;
    LoopClock clock(context);
    std::vector<int> fired;
    const auto start = std::chrono::steady_clock::now();
    auto later = clock.at(clock.now() + 60ms, [&] { fired.push_back(2); });
    auto sooner = clock.at(clock.now() + 20ms, [&] { fired.push_back(1); });
    auto past = clock.at(clock.now() - 1s, [&] { fired.push_back(0); }); // due already: at once, from the loop
    EXPECT_TRUE(fired.empty());

    ASSERT_TRUE(run_until(context, [&] { return fired.size() == 3; }));
    EXPECT_EQ(fired, (std::vector<int>{0, 1, 2}));
    EXPECT_GE(std::chrono::steady_clock::now() - start, 55ms);
}

TEST(LoopClock, CancelledTimersDoNotFire) {
    const scoof::io::IOContext context;
    LoopClock clock(context);
    int fired = 0;
    auto cancelled = clock.at(clock.now() + 10ms, [&] { ++fired; });
    cancelled.cancel();
    {
        auto dropped = clock.at(clock.now() + 10ms, [&] { ++fired; });
    }
    run_for(context, 50ms);
    EXPECT_EQ(fired, 0);
}
