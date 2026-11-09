#include "ui/app/UiContext.h"

#include <imgui.h>
#include <implot.h>

namespace scoof::ui {
    UiContext::UiContext(const ContextOptions& options):
        _settings_file(options.settings_file ? options.settings_file->string() : std::string()),
        _imgui(ImGui::CreateContext()),
        _implot(ImPlot::CreateContext()) {
        ImGuiIO& io = ImGui::GetIO();
        io.IniFilename = options.settings_file ? _settings_file.c_str() : nullptr;
        if (options.docking) {
            io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;
        }
        ImGui::StyleColorsDark();
        // Times as traders read them, of UTC, which ImPlot keeps unless told otherwise.
        ImPlotStyle& plots = ImPlot::GetStyle();
        plots.UseISO8601 = true;
        plots.Use24HourClock = true;
        plots.UseLocalTime = false;
    }

    UiContext::~UiContext() {
        // ImPlot's is of ImGui's, so it goes first.
        ImPlot::DestroyContext(_implot);
        ImGui::DestroyContext(_imgui);
    }

    void UiContext::set_scale(const float scale) {
        ImGuiStyle& style = ImGui::GetStyle();
        style = ImGuiStyle();
        ImGui::StyleColorsDark(&style);
        style.ScaleAllSizes(scale);
        style.FontScaleDpi = scale;
    }
}
