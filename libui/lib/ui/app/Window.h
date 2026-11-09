#pragma once

#include <expected>
#include <functional>
#include <memory>

#include "ui/UiError.h"
#include "ui/app/WindowOptions.h"

namespace scoof::ui {
    namespace details {
        struct WindowState;
    }

    // A window of the desktop, GLFW's, with an OpenGL 3.3 context, drawn by ImGui's backends,
    // and the UiContext its frames are drawn in. One at a time, on the thread that opened it,
    // which is the one GLFW wants: the main thread, on macOS. GLFW and OpenGL stay behind it.
    class Window final {
    public:
        // Fails without a display to open it on, or without OpenGL 3.3, or while another is open.
        [[nodiscard]]
        static std::expected<Window, UiError> open(const WindowOptions& options = {});

        Window(Window&&) noexcept;
        Window& operator=(Window&&) noexcept;
        ~Window();

        // Draws frames until the window is closed, by its user or by close(), calling `frame`
        // for each between ImGui's NewFrame() and Render(): what it draws with ImGui and ImPlot
        // is the frame. Frames come only after something changes, as FramePacer says, unless
        // WindowOptions::wait_for_events is off; at most at the display's rate with vsync;
        // none while minimized. A frame that shows what moves by itself asks for the next
        // with request_frame(); another thread, whose data the window shows, with wake().
        void run(const std::function<void()>& frame);

        // Ends run() once the frame being drawn is done; from a frame, as of a menu's "Quit".
        void close() noexcept;

        // Whether it is closed, or about to be.
        [[nodiscard]]
        bool closing() const noexcept;

    private:
        explicit Window(std::unique_ptr<details::WindowState> state) noexcept;

        std::unique_ptr<details::WindowState> _state;
    };
}
