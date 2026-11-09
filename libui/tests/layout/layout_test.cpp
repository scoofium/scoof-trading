#include <gtest/gtest.h>

#include <imgui.h>
#include <imgui_internal.h>

#include "support/HeadlessUi.h"
#include "ui/geometry/Size.h"
#include "ui/layout/DockId.h"
#include "ui/layout/Dockspace.h"
#include "ui/layout/Side.h"
#include "ui/layout/SideDock.h"
#include "ui/layout/StatusBar.h"

namespace {
    using scoof::ui::test::HeadlessUi;

    constexpr ImVec2 DISPLAY{1280, 720};
    constexpr scoof::ui::Size SIZE{DISPLAY.x, DISPLAY.y};

    // How a frame of a status bar, a dockspace and a window docked into it came out.
    struct Layout final {
        bool in_bar = false;
        bool docked = false;
        ImRect panel{};
    };

    // A frame of the viewer's layout: the bar, then the dockspace, then a window docked in it.
    Layout frame_of(HeadlessUi& ui, const bool with_bar) {
        Layout layout;
        static_cast<void>(ui.frame([&] {
            if (with_bar) {
                scoof::ui::status_bar([&] {
                    ImGui::TextUnformatted("ready");
                    layout.in_bar = true;
                });
            }
            const scoof::ui::DockId dock = scoof::ui::dockspace();
            ImGui::SetNextWindowDockID(dock.value, ImGuiCond_FirstUseEver);
            if (ImGui::Begin("panel")) {
                layout.docked = ImGui::IsWindowDocked();
                layout.panel = ImGui::GetCurrentWindow()->Rect();
            }
            ImGui::End();
        })); // what it drew is not looked at: the windows are
        return layout;
    }
}

TEST(LayoutTest, AWindowDockedFillsTheViewportAboveTheStatusBar) {
    HeadlessUi ui(SIZE);
    // Docking takes effect a frame after it is asked for.
    static_cast<void>(frame_of(ui, true));
    const Layout layout = frame_of(ui, true);

    EXPECT_TRUE(layout.in_bar);
    EXPECT_TRUE(layout.docked);
    const ImGuiWindow* bar = ImGui::FindWindowByName("##status_bar");
    ASSERT_NE(bar, nullptr);
    EXPECT_FLOAT_EQ(bar->Pos.y + bar->Size.y, DISPLAY.y);
    EXPECT_FLOAT_EQ(bar->Size.x, DISPLAY.x);
    EXPECT_GT(bar->Size.y, 0.0f);
    // The panel takes all the rest, and none of the bar.
    EXPECT_FLOAT_EQ(layout.panel.Min.x, 0.0f);
    EXPECT_FLOAT_EQ(layout.panel.Min.y, 0.0f);
    EXPECT_FLOAT_EQ(layout.panel.Max.x, DISPLAY.x);
    EXPECT_FLOAT_EQ(layout.panel.Max.y, bar->Pos.y);
}

TEST(LayoutTest, WithoutABarTheDockspaceIsTheWholeViewport) {
    HeadlessUi ui(SIZE);
    static_cast<void>(frame_of(ui, false));
    const Layout layout = frame_of(ui, false);

    EXPECT_TRUE(layout.docked);
    EXPECT_FLOAT_EQ(layout.panel.Max.y, DISPLAY.y);
    EXPECT_EQ(ImGui::FindWindowByName("##status_bar"), nullptr);
}

namespace {
    // A frame of a dockspace with the windows "side" and "rest" docked side by side, if they
    // are not laid out yet; whether it laid them out.
    bool side_by_side_frame(HeadlessUi& ui) {
        bool laid_out = false;
        static_cast<void>(ui.frame([&] {
            const scoof::ui::DockId dock = scoof::ui::dockspace();
            laid_out = scoof::ui::dock_side_by_side(dock, "side", scoof::ui::Side::left, 0.25f, "rest###rest");
            ImGui::Begin("side");
            ImGui::End();
            // Of another title the next time, but of the same window.
            ImGui::Begin("rest###rest");
            ImGui::End();
        }));
        return laid_out;
    }
}

TEST(LayoutTest, TwoWindowsAreDockedSideBySideTheFirstTime) {
    HeadlessUi ui(SIZE);
    EXPECT_TRUE(side_by_side_frame(ui));
    EXPECT_FALSE(side_by_side_frame(ui)); // laid out once
    EXPECT_FALSE(side_by_side_frame(ui));

    const ImGuiWindow* side = ImGui::FindWindowByName("side");
    const ImGuiWindow* rest = ImGui::FindWindowByName("rest###rest");
    ASSERT_NE(side, nullptr);
    ASSERT_NE(rest, nullptr);
    EXPECT_NE(side->DockNode, nullptr);
    EXPECT_NE(rest->DockNode, nullptr);
    EXPECT_FLOAT_EQ(side->Pos.x, 0.0f);
    EXPECT_NEAR(side->Size.x, DISPLAY.x * 0.25f, 2.0f);
    EXPECT_NEAR(rest->Pos.x, side->Pos.x + side->Size.x, 2.0f);
    EXPECT_NEAR(rest->Pos.x + rest->Size.x, DISPLAY.x, 1.0f);
}

TEST(LayoutTest, AWindowTheUserPlacedIsNotDockedForThem) {
    HeadlessUi ui(SIZE);
    // "side" floating where it was put, before there was any side by side: as a layout of
    // ImGui's settings would have it.
    static_cast<void>(ui.frame([&] {
        static_cast<void>(scoof::ui::dockspace());
        ImGui::SetNextWindowPos({500, 300});
        ImGui::Begin("side");
        ImGui::End();
    }));

    EXPECT_FALSE(side_by_side_frame(ui));
    EXPECT_FALSE(side_by_side_frame(ui));
    const ImGuiWindow* side = ImGui::FindWindowByName("side");
    ASSERT_NE(side, nullptr);
    EXPECT_EQ(side->DockNode, nullptr);
    EXPECT_FLOAT_EQ(side->Pos.x, 500.0f);
}
