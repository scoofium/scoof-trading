#include "ui/layout/Dockspace.h"

#include <imgui.h>

namespace scoof::ui {
    DockId dockspace() {
        return DockId{ImGui::DockSpaceOverViewport(0, ImGui::GetMainViewport(), ImGuiDockNodeFlags_PassthruCentralNode)};
    }
}
