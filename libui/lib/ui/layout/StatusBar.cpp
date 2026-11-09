#include "ui/layout/StatusBar.h"

#include <imgui.h>
#include <imgui_internal.h>

namespace scoof::ui {
    bool begin_status_bar() {
        // A side bar of the viewport, as ImGui's main menu bar is at its top: one line high,
        // with a menu bar for the row ImGui lays it out in.
        constexpr ImGuiWindowFlags FLAGS = ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_MenuBar;
        if (!ImGui::BeginViewportSideBar("##status_bar", ImGui::GetMainViewport(), ImGuiDir_Down, ImGui::GetFrameHeight(), FLAGS)) {
            ImGui::End(); // as ImGui::Begin(), ended whatever it returns
            return false;
        }
        if (!ImGui::BeginMenuBar()) {
            ImGui::End();
            return false;
        }
        return true;
    }

    void end_status_bar() {
        ImGui::EndMenuBar();
        ImGui::End();
    }
}
