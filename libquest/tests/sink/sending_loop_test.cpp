// Tests for the sink's SendingLoop: that it stops, however soon after it was made.

#include <chrono>
#include <cstdlib>
#include <condition_variable>
#include <mutex>
#include <thread>

#include <gtest/gtest.h>

#include "quest/sink/details/SendingLoop.h"

TEST(SendingLoopTest, StopsAtOnceAfterItIsMade) {
    // A stop before the thread reached the loop's run() was lost, and the join hung: done often
    // enough, a thread is that slow to start. The watchdog ends the process rather than the hang
    // ending the test run.
    std::mutex mutex;
    std::condition_variable done_cv;
    bool done = false;
    std::jthread watchdog([&] {
        std::unique_lock lock(mutex);
        if (!done_cv.wait_for(lock, std::chrono::seconds(20), [&] { return done; })) {
            ADD_FAILURE() << "a SendingLoop never stopped";
            std::abort();
        }
    });
    for (int i = 0; i < 2000; ++i) {
        scoof::quest::details::SendingLoop loop;
    }
    {
        const std::scoped_lock lock(mutex);
        done = true;
    }
    done_cv.notify_one();
}

TEST(SendingLoopTest, RunsWhatIsPostedUntilStopped) {
    scoof::quest::details::SendingLoop loop;
    std::mutex mutex;
    std::condition_variable ran_cv;
    bool ran = false;
    loop.context().post([&] {
        const std::scoped_lock lock(mutex);
        ran = true;
        ran_cv.notify_one();
    });
    std::unique_lock lock(mutex);
    EXPECT_TRUE(ran_cv.wait_for(lock, std::chrono::seconds(5), [&] { return ran; }));
    lock.unlock();
    loop.stop();
    loop.stop(); // again: nothing
}
