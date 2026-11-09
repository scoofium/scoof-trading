#include <gtest/gtest.h>

#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <random>
#include <sstream>
#include <string>

#include <imgui.h>
#include <implot.h>
#include <imgui_internal.h>

#include "support/HeadlessUi.h"
#include "ui/app/ContextOptions.h"
#include "ui/app/UiContext.h"
#include "ui/layout/DockId.h"
#include "ui/layout/Dockspace.h"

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

    const scoof::ui::test::FrameDrawn drawn = ui.frame([&] {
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
    EXPECT_TRUE(drawn.valid);
    EXPECT_GT(drawn.vertices, 0);
    EXPECT_FLOAT_EQ(drawn.display.width, 1280.0f);
}

TEST(UiContextTest, TheLayoutIsKeptInTheSettingsFileForTheNextRun) {
    const auto file = std::filesystem::temp_directory_path() / std::format("ui_layout_{:08x}.ini", std::random_device{}());
    const ContextOptions options{.settings_file = file};
    constexpr ImVec2 SIDE_AT{900, 100};
    {
        HeadlessUi ui({1280, 720}, options);
        // A window docked, and another left floating where it was put.
        for (int frame = 0; frame < 3; ++frame) {
            static_cast<void>(ui.frame([&] {
                const scoof::ui::DockId dock = scoof::ui::dockspace();
                ImGui::SetNextWindowDockID(dock.value, ImGuiCond_FirstUseEver);
                ImGui::Begin("panel");
                ImGui::End();
                ImGui::SetNextWindowPos(SIDE_AT, ImGuiCond_FirstUseEver);
                ImGui::SetNextWindowSize({200, 150}, ImGuiCond_FirstUseEver);
                ImGui::Begin("side");
                ImGui::End();
            }));
        }
    } // written as the context goes
    std::stringstream written;
    written << std::ifstream(file).rdbuf();
    EXPECT_NE(written.str().find("[Window][panel]"), std::string::npos) << written.str();
    EXPECT_NE(written.str().find("[Docking]"), std::string::npos) << written.str();

    {
        HeadlessUi ui({1280, 720}, options);
        bool docked = false;
        ImVec2 side{};
        // Asked for nothing of where they go: the file says it.
        for (int frame = 0; frame < 3; ++frame) {
            static_cast<void>(ui.frame([&] {
                static_cast<void>(scoof::ui::dockspace());
                if (ImGui::Begin("panel")) {
                    docked = ImGui::IsWindowDocked();
                }
                ImGui::End();
                if (ImGui::Begin("side")) {
                    side = ImGui::GetWindowPos();
                }
                ImGui::End();
            }));
        }
        EXPECT_TRUE(docked);
        EXPECT_FLOAT_EQ(side.x, SIDE_AT.x);
        EXPECT_FLOAT_EQ(side.y, SIDE_AT.y);
    }
    std::filesystem::remove(file);
}
