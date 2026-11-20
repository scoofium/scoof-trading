// Tests for IOContext::on_signals and SignalWatch, raising real signals in this process. Every
// test keeps a watch on the signals it raises: without one, a signal gets its default
// disposition back, which ends the process.

#include <gtest/gtest.h>

#ifndef _WIN32

#include <chrono>
#include <csignal>
#include <functional>
#include <thread>
#include <vector>

#include "connect/io/IOContext.h"

namespace {
    using scoof::io::IOContext;
    using scoof::io::SignalWatch;
    using namespace std::chrono_literals;

    // Polls `context` until `done()`, for at most 5 seconds; whether `done()`.
    bool run_until(const IOContext& context, const std::function<bool()>& done) {
        const auto deadline = std::chrono::steady_clock::now() + 5s;
        while (!done() && std::chrono::steady_clock::now() < deadline) {
            static_cast<void>(context.poll());
            std::this_thread::sleep_for(1ms);
        }
        return done();
    }

    // Polls for a while, to show that nothing more happens.
    void settle(const IOContext& context) {
        const auto until = std::chrono::steady_clock::now() + 50ms;
        while (std::chrono::steady_clock::now() < until) {
            static_cast<void>(context.poll());
            std::this_thread::sleep_for(1ms);
        }
    }

    SignalWatch watch(const IOContext& context, const std::initializer_list<int> signals, std::move_only_function<void(int)> callback) {
        auto made = context.on_signals(signals, std::move(callback));
        if (!made) {
            ADD_FAILURE() << made.error().message();
            return {};
        }
        return std::move(*made);
    }
}

TEST(SignalWatchTest, DeliversOnTheLoopWithTheSignal) {
    const IOContext context;
    std::vector<int> delivered;
    std::thread::id thread;
    const SignalWatch watching = watch(context, {SIGUSR1, SIGUSR2}, [&](const int signal) {
        delivered.push_back(signal);
        thread = std::this_thread::get_id();
    });
    EXPECT_TRUE(watching.active());

    std::raise(SIGUSR2);
    EXPECT_TRUE(delivered.empty()); // not from inside the signal, only from the loop
    ASSERT_TRUE(run_until(context, [&] { return delivered.size() == 1; }));
    EXPECT_EQ(delivered.front(), SIGUSR2);
    EXPECT_EQ(thread, std::this_thread::get_id());
}

TEST(SignalWatchTest, KeepsWatchingAcrossDeliveries) {
    const IOContext context;
    int count = 0;
    const SignalWatch watching = watch(context, {SIGUSR1}, [&](int) { ++count; });
    for (int i = 1; i <= 3; ++i) {
        std::raise(SIGUSR1);
        ASSERT_TRUE(run_until(context, [&] { return count == i; }));
    }
}

TEST(SignalWatchTest, CancelledWatchHearsNothingWhileOthersDo) {
    const IOContext context;
    int first = 0;
    int second = 0;
    SignalWatch a = watch(context, {SIGUSR1}, [&](int) { ++first; });
    const SignalWatch b = watch(context, {SIGUSR1}, [&](int) { ++second; });

    std::raise(SIGUSR1);
    ASSERT_TRUE(run_until(context, [&] { return first == 1 && second == 1; }));

    a.cancel();
    EXPECT_FALSE(a.active());
    std::raise(SIGUSR1);
    ASSERT_TRUE(run_until(context, [&] { return second == 2; }));
    settle(context);
    EXPECT_EQ(first, 1);
}

TEST(SignalWatchTest, CallbackMayCancelItsOwnWatch) {
    const IOContext context;
    int own = 0;
    int other = 0;
    SignalWatch watching;
    watching = watch(context, {SIGUSR1}, [&](int) {
        ++own;
        watching.cancel(); // from inside its own callback
    });
    const SignalWatch keeper = watch(context, {SIGUSR1}, [&](int) { ++other; });

    std::raise(SIGUSR1);
    ASSERT_TRUE(run_until(context, [&] { return own == 1 && other == 1; }));
    std::raise(SIGUSR1);
    ASSERT_TRUE(run_until(context, [&] { return other == 2; }));
    settle(context);
    EXPECT_EQ(own, 1);
}

TEST(SignalWatchTest, ReplacingAWatchEndsTheOldOne) {
    const IOContext context;
    int old_count = 0;
    int new_count = 0;
    SignalWatch watching = watch(context, {SIGUSR1}, [&](int) { ++old_count; });
    watching = watch(context, {SIGUSR1}, [&](int) { ++new_count; });

    std::raise(SIGUSR1);
    ASSERT_TRUE(run_until(context, [&] { return new_count == 1; }));
    settle(context);
    EXPECT_EQ(old_count, 0);
}

TEST(SignalWatchTest, SignalsThatCannotBeCaughtAreErrors) {
    const IOContext context;
    EXPECT_FALSE(context.on_signals({SIGKILL}, [](int) {}));
    EXPECT_FALSE(context.on_signals({SIGUSR1, 100000}, [](int) {}));
}

TEST(SignalWatchTest, EmptyWatchDoesNothing) {
    SignalWatch watching;
    EXPECT_FALSE(watching.active());
    watching.cancel();
    const SignalWatch moved = std::move(watching);
    EXPECT_FALSE(moved.active());
}

#endif
