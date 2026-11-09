#include <gtest/gtest.h>

#include <utility>

#include <imgui.h>

#include "ui/UiErrc.h"
#include "ui/app/Window.h"
#include "ui/app/WindowOptions.h"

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
        ImGui::TextUnformatted("frame");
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
