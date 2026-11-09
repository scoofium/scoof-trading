#pragma once

#include <concepts>
#include <stdexcept>
#include <utility>

#include <imgui.h>
#include <imgui_impl_null.h>

#include "ui/app/ContextOptions.h"
#include "ui/app/UiContext.h"

namespace scoof::ui::test {
    // A UiContext whose frames are drawn by ImGui's null backends: laid out, and their draw
    // lists made, as a window's would be, for a display of `size`, with no window and no
    // renderer, so that tests run where there is no display. Each frame is 1/60 s after the one
    // before; there is no input but what a test gives ImGui's IO.
    class HeadlessUi final {
    public:
        explicit HeadlessUi(const ImVec2 size = {1280, 720}, const ContextOptions& options = {}):
            _context(options),
            _size(size) {
            if (!ImGui_ImplNull_Init()) {
                throw std::runtime_error("ImGui's null backends failed");
            }
        }

        HeadlessUi(const HeadlessUi&) = delete;
        HeadlessUi& operator=(const HeadlessUi&) = delete;

        ~HeadlessUi() {
            ImGui_ImplNull_Shutdown();
        }

        // Draws a frame of what `draw` draws, between ImGui's NewFrame() and Render(), and
        // gives what it came to.
        template<std::invocable F>
        const ImDrawData& frame(F&& draw) {
            ImGui_ImplNull_NewFrame();
            ImGui::GetIO().DisplaySize = _size; // the null platform's own is 1920x1080
            ImGui::NewFrame();
            std::forward<F>(draw)();
            ImGui::Render();
            ImGui_ImplNullRender_RenderDrawData(ImGui::GetDrawData());
            return *ImGui::GetDrawData();
        }

        UiContext& context() noexcept {
            return _context;
        }

    private:
        UiContext _context;
        ImVec2 _size;
    };
}
