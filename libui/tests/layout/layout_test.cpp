#include <gtest/gtest.h>

#include <imgui.h>
#include <imgui_internal.h>

#include "support/HeadlessUi.h"
#include "ui/layout/Dockspace.h"
#include "ui/layout/StatusBar.h"

namespace {
    using scoof::ui::test::HeadlessUi;

    constexpr ImVec2 DISPLAY{1280, 720};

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
            const ImGuiID dock = scoof::ui::dockspace();
            ImGui::SetNextWindowDockID(dock, ImGuiCond_FirstUseEver);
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
    HeadlessUi ui(DISPLAY);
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
    HeadlessUi ui(DISPLAY);
    static_cast<void>(frame_of(ui, false));
    const Layout layout = frame_of(ui, false);

    EXPECT_TRUE(layout.docked);
    EXPECT_FLOAT_EQ(layout.panel.Max.y, DISPLAY.y);
    EXPECT_EQ(ImGui::FindWindowByName("##status_bar"), nullptr);
}
