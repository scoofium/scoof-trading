#pragma once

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
        ContextOptions context{};
    };
}
