#include <gtest/gtest.h>

#include <array>
#include <string>

#include <imgui.h>
#include <imgui_internal.h>

#include "HeadlessUi.h"
#include "ui/widget/Controls.h"
#include "ui/widget/IdScope.h"
#include "ui/widget/Panel.h"
#include "ui/widget/Table.h"
#include "ui/widget/TableColumn.h"
#include "ui/widget/Text.h"

namespace {
    using namespace scoof::ui;
    using scoof::ui::test::HeadlessUi;

    constexpr std::array COLUMNS{TableColumn{"Name", 2.0f}, TableColumn{"Count", 1.0f}};
}

TEST(WidgetsTest, APanelIsAWindowWhileItLives) {
    HeadlessUi ui;
    bool open = false;
    static_cast<void>(ui.frame([&] {
        ui.fill_display_with_next_window();
        const Panel panel{"Title###panel"};
        open = static_cast<bool>(panel);
        text("in it");
        // Ended with it, so that ImGui's stack is as it was: the frame would assert otherwise.
    }));

    EXPECT_TRUE(open);
    // Known by what follows "###", whatever its title.
    const auto rect = ui.window_rect("Another title###panel");
    ASSERT_TRUE(rect);
    EXPECT_FLOAT_EQ(rect->width, 1280.0f);
    EXPECT_FALSE(ui.is_docked("Title###panel"));
}

TEST(WidgetsTest, TextIsShownAsItIs) {
    HeadlessUi ui;
    // No format of printf's is read in it: "%s" and "%n" with nothing to put in them would read
    // and write what is not theirs, which the sanitizers would catch.
    const auto texts = [&] {
        const Panel panel{"text"};
        text("100% sure, %s %d");
        text(Colour{1, 0, 0}, "red %n");
        text_wrapped("wrapped %x");
        text_faint("faint %%");
    };
    // A window is hidden its first frame, as ImGui sizes it to what it holds.
    static_cast<void>(ui.frame(texts));
    const auto drawn = ui.frame(texts);
    EXPECT_TRUE(drawn.valid);
    EXPECT_GT(drawn.vertices, 0);
}

TEST(WidgetsTest, ARowOfATableIsSelectedByAClick) {
    HeadlessUi ui;
    int clicked = -1;
    ImRect first_row{};
    const auto frame = [&] {
        static_cast<void>(ui.frame([&] {
            ui.fill_display_with_next_window();
            const Panel panel{"table"};
            if (Table table{"##rows", COLUMNS}) {
                for (int row = 0; row < 3; ++row) {
                    table.next_row();
                    table.next_cell();
                    const IdScope scope{row};
                    // Rows of the same label, told apart by their scopes.
                    if (selectable("same", row == 1)) {
                        clicked = row;
                    }
                    if (row == 0) {
                        first_row = ImRect(ImGui::GetItemRectMin(), ImGui::GetItemRectMax());
                    }
                    table.next_cell();
                    text(std::to_string(row));
                }
            }
        }));
    };
    frame();
    frame();

    ui.move_mouse(first_row.GetCenter().x, first_row.GetCenter().y);
    frame();
    ui.mouse_button(true);
    frame();
    ui.mouse_button(false);
    frame();

    EXPECT_EQ(clicked, 0);
}

TEST(WidgetsTest, ASmallButtonIsClickedAndATooltipShownOverIt) {
    HeadlessUi ui;
    bool clicked = false;
    ImRect button{};
    bool tooltip_shown = false;
    const auto frame = [&] {
        static_cast<void>(ui.frame([&] {
            ui.fill_display_with_next_window();
            const Panel panel{"buttons"};
            if (small_button("Rescan")) {
                clicked = true;
            }
            button = ImRect(ImGui::GetItemRectMin(), ImGui::GetItemRectMax());
            tooltip(std::string("lists again"));
            const ImGuiWindow* shown = ImGui::FindWindowByName("##Tooltip_00");
            tooltip_shown = shown != nullptr && shown->Active;
            same_line();
            text("beside it");
        }));
    };
    frame();
    ui.move_mouse(button.GetCenter().x, button.GetCenter().y);
    frame();
    frame();
    EXPECT_TRUE(tooltip_shown);
    ui.mouse_button(true);
    frame();
    ui.mouse_button(false);
    frame();

    EXPECT_TRUE(clicked);
}
