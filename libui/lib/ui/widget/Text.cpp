#include "ui/widget/Text.h"

#include <imgui.h>

#include "ui/details/ImGuiTypes.h"

namespace scoof::ui {
    void text(const std::string_view line) {
        ImGui::TextUnformatted(line.data(), line.data() + line.size());
    }

    void text(const Colour colour, const std::string_view line) {
        ImGui::PushStyleColor(ImGuiCol_Text, details::to_imgui(colour));
        text(line);
        ImGui::PopStyleColor();
    }

    void text_wrapped(const std::string_view text) {
        ImGui::PushTextWrapPos(0.0f); // the window's right edge
        ImGui::TextUnformatted(text.data(), text.data() + text.size());
        ImGui::PopTextWrapPos();
    }

    void text_faint(const std::string_view line) {
        ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyle().Colors[ImGuiCol_TextDisabled]);
        text(line);
        ImGui::PopStyleColor();
    }
}
