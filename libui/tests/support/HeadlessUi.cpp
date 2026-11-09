#include "HeadlessUi.h"

#include <stdexcept>
#include <string>

#include <imgui.h>
#include <imgui_impl_null.h>
#include <imgui_internal.h>

#include "ui/details/ImGuiTypes.h"

namespace scoof::ui::test {
    HeadlessUi::HeadlessUi(const Size size, const ContextOptions& options):
        _context(options),
        _size(size) {
        if (!ImGui_ImplNull_Init()) {
            throw std::runtime_error("ImGui's null backends failed");
        }
    }

    HeadlessUi::~HeadlessUi() {
        ImGui_ImplNull_Shutdown();
    }

    void HeadlessUi::begin_frame() {
        ImGui_ImplNull_NewFrame();
        ImGui::GetIO().DisplaySize = details::to_imgui(_size); // the null platform's own is 1920x1080
        ImGui::NewFrame();
    }

    FrameDrawn HeadlessUi::end_frame() {
        ImGui::Render();
        ImDrawData* drawn = ImGui::GetDrawData();
        ImGui_ImplNullRender_RenderDrawData(drawn);
        return FrameDrawn{.valid = drawn->Valid, .vertices = drawn->TotalVtxCount, .display = Size{drawn->DisplaySize.x, drawn->DisplaySize.y}};
    }

    void HeadlessUi::fill_display_with_next_window() {
        ImGui::SetNextWindowPos({0, 0});
        ImGui::SetNextWindowSize(details::to_imgui(_size));
    }

    void HeadlessUi::move_mouse(const float x, const float y) {
        ImGui::GetIO().AddMousePosEvent(x, y);
    }

    void HeadlessUi::mouse_button(const bool down) {
        ImGui::GetIO().AddMouseButtonEvent(ImGuiMouseButton_Left, down);
    }

    void HeadlessUi::key(const Key key, const bool down) {
        ImGui::GetIO().AddKeyEvent(details::to_imgui(key), down);
    }

    std::optional<Rect> HeadlessUi::window_rect(const std::string_view name) const {
        const ImGuiWindow* window = ImGui::FindWindowByName(std::string(name).c_str());
        if (window == nullptr) {
            return std::nullopt;
        }
        return Rect{.x = window->Pos.x, .y = window->Pos.y, .width = window->Size.x, .height = window->Size.y};
    }

    bool HeadlessUi::is_docked(const std::string_view name) const {
        const ImGuiWindow* window = ImGui::FindWindowByName(std::string(name).c_str());
        return window != nullptr && window->DockNode != nullptr;
    }
}
