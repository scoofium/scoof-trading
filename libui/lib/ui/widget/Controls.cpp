#include "ui/widget/Controls.h"

#include <string>

#include <imgui.h>

namespace scoof::ui {
    bool small_button(const std::string_view label) {
        return ImGui::SmallButton(std::string(label).c_str());
    }

    void same_line() {
        ImGui::SameLine();
    }

    bool selectable(const std::string_view label, const bool selected) {
        // Spanning all of a table's columns, which outside of one is the line.
        return ImGui::Selectable(std::string(label).c_str(), selected, ImGuiSelectableFlags_SpanAllColumns);
    }

    void tooltip(const std::string_view text) {
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("%.*s", static_cast<int>(text.size()), text.data());
        }
    }
}
