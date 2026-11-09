#include "ui/widget/TextFilter.h"

#include <cfloat>
#include <string>

#include <imgui.h>

namespace scoof::ui {
    TextFilter::TextFilter():
        _filter(std::make_unique<ImGuiTextFilter>()) {}

    TextFilter::TextFilter(TextFilter&&) noexcept = default;
    TextFilter& TextFilter::operator=(TextFilter&&) noexcept = default;
    TextFilter::~TextFilter() = default;

    bool TextFilter::draw(const std::string_view hint) {
        ImGui::SetNextItemWidth(-FLT_MIN);
        // Of the filter's address, so that two filters of a window are two boxes.
        ImGui::PushID(_filter.get());
        const bool changed = _filter->DrawWithHint("##filter", std::string(hint).c_str());
        ImGui::PopID();
        return changed;
    }

    bool TextFilter::passes(const std::string_view text) const {
        return _filter->PassFilter(text.data(), text.data() + text.size());
    }
}
