#pragma once

#include <string>

#include "ui/app/ContextOptions.h"

struct ImGuiContext;
struct ImPlotContext;

namespace scoof::ui {
    // ImGui's context and ImPlot's, made and made current while this lives: what libui's frames
    // are drawn in, whether in a Window or with no display, as in tests. ImGui and ImPlot keep
    // their current context in a global, so there is one at a time, on one thread: that which
    // draws the frames.
    class UiContext final {
    public:
        explicit UiContext(const ContextOptions& options = {});

        UiContext(const UiContext&) = delete;
        UiContext& operator=(const UiContext&) = delete;
        ~UiContext();

        // Scales the style and the fonts by `scale`, the display's content scale, from the
        // default style each time, so that it may be called again as the window moves to a
        // display of another scale.
        void set_scale(float scale);

    private:
        std::string _settings_file; // ImGui keeps a pointer to it, not a copy
        ImGuiContext* _imgui;
        ImPlotContext* _implot;
    };
}
