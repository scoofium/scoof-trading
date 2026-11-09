#include "ui/layout/SideDock.h"

#include <initializer_list>

#include <imgui_internal.h>

namespace scoof::ui {
    bool dock_side_by_side(const ImGuiID dockspace, const char* side, const ImGuiDir at, const float share, const char* rest) {
        const ImGuiDockNode* node = ImGui::DockBuilderGetNode(dockspace);
        if (node == nullptr || !node->IsEmpty()) {
            return false;
        }
        // Nor once either window is somewhere already, docked elsewhere or floating where the
        // user put it: by the settings ImGui read, or, in this run, as it is, ImGui making its
        // settings only as it writes them.
        for (const char* name: {side, rest}) {
            if (ImGui::FindWindowSettingsByID(ImHashStr(name)) != nullptr || ImGui::FindWindowByName(name) != nullptr) {
                return false;
            }
        }
        ImGuiID side_node = 0;
        ImGuiID rest_node = 0;
        static_cast<void>(ImGui::DockBuilderSplitNode(dockspace, at, share, &side_node, &rest_node)); // the dockspace's own id: given
        ImGui::DockBuilderDockWindow(side, side_node);
        ImGui::DockBuilderDockWindow(rest, rest_node);
        ImGui::DockBuilderFinish(dockspace);
        return true;
    }
}
