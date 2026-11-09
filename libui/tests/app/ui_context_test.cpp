#include <gtest/gtest.h>

#include <cstring>
#include <filesystem>

#include <imgui.h>
#include <implot.h>

#include "support/HeadlessUi.h"
#include "ui/app/ContextOptions.h"
#include "ui/app/UiContext.h"

namespace {
    using scoof::ui::ContextOptions;
    using scoof::ui::UiContext;
    using scoof::ui::test::HeadlessUi;
}

TEST(UiContextTest, ImGuisAndImPlotsContextsAreCurrentWhileItLives) {
    EXPECT_EQ(ImGui::GetCurrentContext(), nullptr);
    {
        const UiContext context;
        EXPECT_NE(ImGui::GetCurrentContext(), nullptr);
        EXPECT_NE(ImPlot::GetCurrentContext(), nullptr);
    }
    EXPECT_EQ(ImGui::GetCurrentContext(), nullptr);
    EXPECT_EQ(ImPlot::GetCurrentContext(), nullptr);
}

TEST(UiContextTest, SettingsAreKeptOnlyInTheFileGiven) {
    {
        const UiContext context;
        EXPECT_EQ(ImGui::GetIO().IniFilename, nullptr);
    }
    const std::filesystem::path file = std::filesystem::path("viewer") / "layout.ini";
    const UiContext context(ContextOptions{.settings_file = file});
    ASSERT_NE(ImGui::GetIO().IniFilename, nullptr);
    EXPECT_STREQ(ImGui::GetIO().IniFilename, file.string().c_str());
}

TEST(UiContextTest, DockingIsOnUnlessTurnedOff) {
    {
        const UiContext context;
        EXPECT_NE(ImGui::GetIO().ConfigFlags & ImGuiConfigFlags_DockingEnable, 0);
    }
    const UiContext context(ContextOptions{.docking = false});
    EXPECT_EQ(ImGui::GetIO().ConfigFlags & ImGuiConfigFlags_DockingEnable, 0);
}

TEST(UiContextTest, AScaleIsOfTheDefaultStyleEachTime) {
    UiContext context;
    const ImGuiStyle plain;

    context.set_scale(2.0f);
    EXPECT_FLOAT_EQ(ImGui::GetStyle().WindowPadding.x, plain.WindowPadding.x * 2.0f);
    EXPECT_FLOAT_EQ(ImGui::GetStyle().FontScaleDpi, 2.0f);
    // Not compounded, as ImGuiStyle::ScaleAllSizes() alone would be.
    context.set_scale(2.0f);
    EXPECT_FLOAT_EQ(ImGui::GetStyle().WindowPadding.x, plain.WindowPadding.x * 2.0f);
    context.set_scale(1.0f);
    EXPECT_FLOAT_EQ(ImGui::GetStyle().WindowPadding.x, plain.WindowPadding.x);
    EXPECT_FLOAT_EQ(ImGui::GetStyle().FontScaleDpi, 1.0f);
}

TEST(UiContextTest, APlotIsDrawnWithNoDisplay) {
    HeadlessUi ui;
    const double xs[] = {0.0, 1.0, 2.0};
    const double ys[] = {1.0, 3.0, 2.0};
    bool plotted = false;

    const ImDrawData& drawn = ui.frame([&] {
        ImGui::SetNextWindowSize({400, 300});
        if (ImGui::Begin("chart")) {
            if (ImPlot::BeginPlot("line")) {
                ImPlot::PlotLine("ys", xs, ys, 3);
                ImPlot::EndPlot();
                plotted = true;
            }
        }
        ImGui::End();
    });

    EXPECT_TRUE(plotted);
    EXPECT_TRUE(drawn.Valid);
    EXPECT_GT(drawn.TotalVtxCount, 0);
    EXPECT_FLOAT_EQ(drawn.DisplaySize.x, 1280.0f);
}
