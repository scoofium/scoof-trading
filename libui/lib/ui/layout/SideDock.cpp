#include "ui/layout/SideDock.h"

#include <initializer_list>
#include <string>

#include <imgui_internal.h>

#include "ui/details/ImGuiTypes.h"

namespace scoof::ui {
    bool dock_side_by_side(const DockId dock, const std::string_view side_window, const Side at, const float share, const std::string_view rest_window) {
        const ImGuiID dockspace = dock.value;
        const std::string side(side_window);
        const std::string rest(rest_window);
        const ImGuiDockNode* node = ImGui::DockBuilderGetNode(dockspace);
        if (node == nullptr || !node->IsEmpty()) {
            return false;
        }
        // Nor once either window is somewhere already, docked elsewhere or floating where the
        // user put it: by the settings ImGui read, or, in this run, as it is, ImGui making its
        // settings only as it writes them.
        for (const std::string* name: {&side, &rest}) {
            if (ImGui::FindWindowSettingsByID(ImHashStr(name->c_str())) != nullptr || ImGui::FindWindowByName(name->c_str()) != nullptr) {
                return false;
            }
        }
        ImGuiID side_node = 0;
        ImGuiID rest_node = 0;
        static_cast<void>(ImGui::DockBuilderSplitNode(dockspace, details::to_imgui(at), share, &side_node, &rest_node)); // the dockspace's own id: given
        ImGui::DockBuilderDockWindow(side.c_str(), side_node);
        ImGui::DockBuilderDockWindow(rest.c_str(), rest_node);
        ImGui::DockBuilderFinish(dockspace);
        return true;
    }
}
