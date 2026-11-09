#pragma once

#include <string_view>

#include "ui/layout/DockId.h"
#include "ui/layout/Side.h"

namespace scoof::ui {
    // Docks the window named `side` along the `at` edge of the dockspace `dockspace`, taking
    // `share` of it, and the window named `rest` in what is left: a layout to start from, made
    // only while the dockspace is empty and neither window has been anywhere, as the first
    // time, so that a layout the user made, which ImGui keeps in its settings, is left as it
    // is. Call it each frame after dockspace(), before the windows; true the frame it laid
    // them out.
    bool dock_side_by_side(DockId dockspace, std::string_view side, Side at, float share, std::string_view rest);
}
