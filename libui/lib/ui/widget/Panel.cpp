#include "ui/widget/Panel.h"

#include <imgui.h>

namespace scoof::ui {
    Panel::Panel(const std::string_view name):
        _open(ImGui::Begin(std::string(name).c_str())) {}

    Panel::~Panel() {
        ImGui::End(); // whatever Begin() returned
    }
}
