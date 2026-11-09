#include "ui/layout/Dockspace.h"

namespace scoof::ui {
    ImGuiID dockspace() {
        return ImGui::DockSpaceOverViewport(0, ImGui::GetMainViewport(), ImGuiDockNodeFlags_PassthruCentralNode);
    }
}
