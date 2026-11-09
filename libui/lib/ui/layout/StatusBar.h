#pragma once

#include <concepts>
#include <utility>

namespace scoof::ui {
    // Begins a bar of one line along the bottom of the main viewport, taking its height from
    // the work area of what is drawn after it: drawn before dockspace(), so that what is docked
    // stays above it. What is drawn until end_status_bar() is in it, laid out in a row. As
    // ImGui::BeginMainMenuBar(), true if it is to be drawn into, and then only is
    // end_status_bar() to be called; false when the viewport has no room for it.
    [[nodiscard]]
    bool begin_status_bar();
    void end_status_bar();

    // The bar, with what `draw` draws in it.
    template<std::invocable F>
    void status_bar(F&& draw) {
        if (begin_status_bar()) {
            std::forward<F>(draw)();
            end_status_bar();
        }
    }
}
