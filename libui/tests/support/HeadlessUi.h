#pragma once

#include <concepts>
#include <optional>
#include <string_view>
#include <utility>

#include "FrameDrawn.h"
#include "ui/app/ContextOptions.h"
#include "ui/app/UiContext.h"
#include "ui/geometry/Rect.h"
#include "ui/geometry/Size.h"
#include "ui/input/Key.h"

namespace scoof::ui::test {
    // A UiContext whose frames are drawn by ImGui's null backends: laid out, and their draw
    // lists made, as a window's would be, for a display of `size`, with no window and no
    // renderer, so that tests run where there is no display. Each frame is 1/60 s after the one
    // before; there is no input but what a test gives, for the frames after. In libui's types,
    // so that a test of a program on libui needs no more of ImGui than the program does.
    class HeadlessUi final {
    public:
        explicit HeadlessUi(Size size = {1280, 720}, const ContextOptions& options = {});

        HeadlessUi(const HeadlessUi&) = delete;
        HeadlessUi& operator=(const HeadlessUi&) = delete;
        ~HeadlessUi();

        // Draws a frame of what `draw` draws, between ImGui's NewFrame() and Render().
        template<std::invocable F>
        FrameDrawn frame(F&& draw) {
            begin_frame();
            std::forward<F>(draw)();
            return end_frame();
        }

        // The window begun next in a frame, by a Panel, fills the display, rather than taking
        // ImGui's small default size: as a window docked alone in a dockspace would.
        void fill_display_with_next_window();

        // Input, for the frames after.
        void move_mouse(float x, float y);
        void mouse_button(bool down);
        void key(Key key, bool down);

        // Where the window of `name` was in the last frame, as Panel names it; nothing if there
        // was none of that name.
        [[nodiscard]]
        std::optional<Rect> window_rect(std::string_view name) const;

        // Whether it was docked, in a dockspace or into another window.
        [[nodiscard]]
        bool is_docked(std::string_view name) const;

        [[nodiscard]]
        UiContext& context() noexcept {
            return _context;
        }

    private:
        void begin_frame();
        FrameDrawn end_frame();

        UiContext _context;
        Size _size;
    };
}
