#include "ui/widget/TextFilter.h"

#include <algorithm>
#include <cfloat>
#include <cstddef>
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

    void TextFilter::set(const std::string_view typed) {
        // Its buffer is ImGui's, of a fixed size, its last byte kept for the terminator.
        const std::size_t length = std::min(typed.size(), sizeof(_filter->InputBuf) - 1);
        std::copy_n(typed.data(), length, _filter->InputBuf);
        _filter->InputBuf[length] = '\0';
        _filter->Build();
    }

    std::string TextFilter::typed() const {
        return std::string(_filter->InputBuf);
    }

    bool TextFilter::passes(const std::string_view text) const {
        return _filter->PassFilter(text.data(), text.data() + text.size());
    }
}
