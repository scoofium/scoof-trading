#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <thread>
#include <utility>

#include "ui/UiErrc.h"
#include "ui/app/RequestFrame.h"
#include "ui/app/Wake.h"
#include "ui/app/Window.h"
#include "ui/app/WindowOptions.h"
#include "ui/widget/Text.h"

// These open a real window, hidden: they need a display and OpenGL 3.3 (the "display" label).
namespace {
    using scoof::ui::UiErrc;
    using scoof::ui::Window;
    using scoof::ui::WindowOptions;

    WindowOptions hidden() {
        // Without vsync, as a hidden window may never be shown a frame to wait for.
        return WindowOptions{.title = "ui_window_test", .width = 640, .height = 480, .visible = false, .vsync = false};
    }
}

TEST(WindowTest, FramesAreDrawnUntilItIsClosed) {
    auto window = Window::open(hidden());
    ASSERT_TRUE(window) << window.error().detail;
    EXPECT_FALSE(window->closing());

    int frames = 0;
    window->run([&] {
        ++frames;
        scoof::ui::text("frame");
        if (frames == 3) {
            window->close();
        }
    });

    EXPECT_EQ(frames, 3);
    EXPECT_TRUE(window->closing());
}

TEST(WindowTest, OneIsOpenAtATime) {
    auto first = Window::open(hidden());
    ASSERT_TRUE(first) << first.error().detail;

    const auto second = Window::open(hidden());
    ASSERT_FALSE(second);
    EXPECT_EQ(second.error().errc, UiErrc::already_open);

    // Moved, it is still the one open; gone, another can be.
    Window moved = std::move(*first);
    EXPECT_FALSE(Window::open(hidden()));
    { const Window gone = std::move(moved); }
    const auto third = Window::open(hidden());
    EXPECT_TRUE(third) << third.error().detail;
}

TEST(WindowTest, AWindowLeftAloneDrawsAFrameOnlyNowAndThen) {
    WindowOptions options = hidden();
    options.idle_frame_after = std::chrono::milliseconds(100);
    auto window = Window::open(options);
    ASSERT_TRUE(window) << window.error().detail;

    // A hidden window has no input: after the first frames, one each 100 ms, for 0.6 s.
    const auto start = std::chrono::steady_clock::now();
    int frames = 0;
    window->run([&] {
        ++frames;
        if (std::chrono::steady_clock::now() - start >= std::chrono::milliseconds(600)) {
            window->close();
        }
    });

    // Drawn one after another, without vsync, it would have been thousands.
    EXPECT_GE(frames, 4);
    EXPECT_LE(frames, 15);
}

TEST(WindowTest, AFrameAskedForComesWithoutWaiting) {
    WindowOptions options = hidden();
    options.idle_frame_after = std::chrono::seconds(30);
    auto window = Window::open(options);
    ASSERT_TRUE(window) << window.error().detail;

    const auto start = std::chrono::steady_clock::now();
    int frames = 0;
    window->run([&] {
        if (++frames == 50) {
            window->close();
        }
        scoof::ui::request_frame();
    });

    EXPECT_EQ(frames, 50);
    // Each waiting for its 30 s, it would not be through yet.
    EXPECT_LT(std::chrono::steady_clock::now() - start, std::chrono::seconds(10));
}

TEST(WindowTest, FramesComeOneAfterAnotherIfToldNotToWait) {
    WindowOptions options = hidden();
    options.wait_for_events = false;
    options.idle_frame_after = std::chrono::seconds(30);
    auto window = Window::open(options);
    ASSERT_TRUE(window) << window.error().detail;

    int frames = 0;
    window->run([&] {
        if (++frames == 50) {
            window->close();
        }
    });

    EXPECT_EQ(frames, 50);
}

TEST(WindowTest, AWakeFromAnotherThreadEndsTheWait) {
    WindowOptions options = hidden();
    options.idle_frame_after = std::chrono::seconds(30);
    auto window = Window::open(options);
    ASSERT_TRUE(window) << window.error().detail;

    // Woken 0.2 s on, while it waits its 30 s, as data loaded on a thread would.
    const auto start = std::chrono::steady_clock::now();
    std::atomic<bool> woken{false};
    std::jthread waker([&] {
        std::this_thread::sleep_for(std::chrono::milliseconds(200));
        woken = true;
        scoof::ui::wake();
    });
    int frames_after = 0;
    window->run([&] {
        if (woken && ++frames_after == 1) {
            window->close();
        }
    });

    EXPECT_EQ(frames_after, 1);
    EXPECT_LT(std::chrono::steady_clock::now() - start, std::chrono::seconds(10));
}

TEST(WindowTest, WakesComeSafelyWhileWindowsOpenAndClose) {
    std::atomic<bool> done{false};
    std::jthread waker([&] {
        while (!done) {
            scoof::ui::wake();
        }
    });
    for (int round = 0; round < 5; ++round) {
        auto window = Window::open(hidden());
        ASSERT_TRUE(window) << window.error().detail;
        int frames = 0;
        window->run([&] {
            if (++frames == 5) {
                window->close();
            }
        });
        EXPECT_EQ(frames, 5);
    }
    done = true;
}
