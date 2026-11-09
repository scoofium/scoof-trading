#pragma once

#include "ui/geometry/Size.h"

namespace scoof::ui::test {
    // What a frame of HeadlessUi came to.
    struct FrameDrawn final {
        bool valid = false; // whether ImGui made draw lists of it
        int vertices = 0;   // of all of them
        Size display{};
    };
}
