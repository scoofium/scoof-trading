#include "ui/widget/IdScope.h"

#include <imgui.h>

namespace scoof::ui {
    IdScope::IdScope(const void* id) {
        ImGui::PushID(id);
    }

    IdScope::IdScope(const std::string_view id) {
        ImGui::PushID(id.data(), id.data() + id.size());
    }

    IdScope::IdScope(const int id) {
        ImGui::PushID(id);
    }

    IdScope::~IdScope() {
        ImGui::PopID();
    }
}
