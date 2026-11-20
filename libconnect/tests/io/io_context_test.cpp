// Tests for IOContext and Timer, which need no network.

#include <atomic>
#include <chrono>
#include <functional>
#include <thread>
#include <vector>

#include <gtest/gtest.h>

#include "connect/io/IOContext.h"

namespace {
    using scoof::io::IOContext;
    using scoof::io::Timer;
    using namespace std::chrono_literals;

    // Runs `context` until it is stopped, or for at most `deadline`.
    void run_for_at_most(const IOContext& context, const std::chrono::milliseconds deadline = 10s) {
        const Timer watchdog = context.after(deadline, [&context] { context.stop(); });
        context.run();
    }
}

TEST(IOContextTest, PollDoesNotBlockWhenIdle) {
    const IOContext context;
    const auto start = std::chrono::steady_clock::now();
    EXPECT_EQ(context.poll(), 0u);
    EXPECT_LT(std::chrono::steady_clock::now() - start, 100ms);
}

TEST(IOContextTest, RunWaitsUntilStop) {
    const IOContext context;
    std::atomic<bool> returned{false};
    std::thread runner([&] {
        context.run();
        returned = true;
    });
    std::this_thread::sleep_for(50ms);
    EXPECT_FALSE(returned) << "run() returned with nothing to do";

    context.stop();
    runner.join();
    EXPECT_TRUE(returned);
}

TEST(IOContextTest, PostFromAnotherThreadRunsOnTheLoopInOrder) {
    const IOContext context;
    std::vector<int> order;
    std::thread::id loop_thread;
    std::jthread producer([&] {
        for (int i = 0; i < 3; ++i) {
            context.post([&order, i] { order.push_back(i); });
        }
        context.post([&] {
            loop_thread = std::this_thread::get_id();
            context.stop();
        });
    });
    run_for_at_most(context);

    EXPECT_EQ(order, (std::vector{0, 1, 2}));
    EXPECT_EQ(loop_thread, std::this_thread::get_id());
}

TEST(TimerTest, FiresAfterItsDelay) {
    const IOContext context;
    const auto start = std::chrono::steady_clock::now();
    std::chrono::steady_clock::duration fired_after{};
    const Timer timer = context.after(30ms, [&] {
        fired_after = std::chrono::steady_clock::now() - start;
        context.stop();
    });
    EXPECT_TRUE(timer.pending());
    run_for_at_most(context);

    EXPECT_GE(fired_after, 30ms);
    EXPECT_FALSE(timer.pending());
}

TEST(TimerTest, CancelledTimerDoesNotFire) {
    const IOContext context;
    bool fired = false;
    Timer timer = context.after(10ms, [&] { fired = true; });
    timer.cancel();
    EXPECT_FALSE(timer.pending());
    const Timer stop = context.after(50ms, [&] { context.stop(); });
    run_for_at_most(context);

    EXPECT_FALSE(fired);
}

TEST(TimerTest, DestroyedOrReplacedTimerDoesNotFire) {
    const IOContext context;
    int fired = 0;
    {
        const Timer dropped = context.after(10ms, [&] { fired += 100; });
    }
    Timer replaced = context.after(10ms, [&] { fired += 10; });
    replaced = context.after(20ms, [&] { fired += 1; });
    const Timer stop = context.after(60ms, [&] { context.stop(); });
    run_for_at_most(context);

    EXPECT_EQ(fired, 1);
}

TEST(TimerTest, CallbackMayRearmItsOwnTimer) {
    // The way to repeat: each run assigns the next timer to the handle that held it.
    const IOContext context;
    int runs = 0;
    Timer timer;
    std::function<void()> tick = [&] {
        if (++runs == 3) {
            return context.stop();
        }
        timer = context.after(5ms, tick);
    };
    timer = context.after(5ms, tick);
    run_for_at_most(context);

    EXPECT_EQ(runs, 3);
}

TEST(TimerTest, EmptyTimerDoesNothing) {
    Timer timer;
    EXPECT_FALSE(timer.pending());
    timer.cancel();
    Timer moved = std::move(timer);
    EXPECT_FALSE(moved.pending());
}
