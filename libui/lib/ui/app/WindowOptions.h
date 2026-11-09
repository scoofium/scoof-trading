#pragma once

#include <chrono>
#include <string>

#include "ui/app/ContextOptions.h"

namespace scoof::ui {
    // How a Window is opened.
    struct WindowOptions final {
        std::string title = "scoof";
        // Its size in screen coordinates, which a display of a content scale above 1 shows
        // larger in pixels.
        int width = 1600;
        int height = 900;
        // Shown; a hidden window draws all the same, for tests.
        bool visible = true;
        // Frames at the display's rate, rather than as fast as they are drawn.
        bool vsync = true;
        // Frames only after something changes (see FramePacer), rather than one after another
        // always, which a window that animates on its own would rather.
        bool wait_for_events = true;
        // Waiting for a change, a frame after this long without one, of what is due by time
        // alone, such as ImGui's saving of its settings.
        std::chrono::milliseconds idle_frame_after{1000};
        ContextOptions context{};
    };
}
