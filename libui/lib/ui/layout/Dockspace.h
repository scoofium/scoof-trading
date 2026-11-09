#pragma once

#include <imgui.h>

namespace scoof::ui {
    // A dockspace over the main viewport's work area, what bars along its edges leave of it:
    // where windows are docked, each frame's first window after the bars. Its middle is see-
    // through, so that what is drawn behind shows where nothing is docked. Its id, for docking
    // a window into it with ImGui::SetNextWindowDockID(). Needs ContextOptions::docking.
    ImGuiID dockspace();
}
