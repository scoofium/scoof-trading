#include <gtest/gtest.h>

#include <imgui.h>
#include <implot.h>

#include "HeadlessUi.h"
#include "ui/plot/time/TimeAxis.h"

namespace {
    using scoof::ui::TimeAxis;
    using scoof::ui::test::HeadlessUi;

    // A frame of a plot `width` wide whose x axis is `axis`, in a window filling the display.
    void plot_of(HeadlessUi& ui, TimeAxis& axis, const float width) {
        static_cast<void>(ui.frame([&] {
            ui.fill_display_with_next_window();
            if (ImGui::Begin("window", nullptr, ImGuiWindowFlags_NoDecoration)) {
                if (ImPlot::BeginPlot("plot", {width, 300})) {
                    axis.setup();
                    axis.measure();
                    ImPlot::EndPlot();
                }
            }
            ImGui::End();
        }));
    }
}

TEST(TimeAxisTest, ARangeOfNoTimeIsNoRange) {
    TimeAxis axis(100.0, 200.0);
    axis.show(300.0, 300.0);
    axis.show(300.0, 250.0);
    EXPECT_EQ(axis.from(), 100.0);
    EXPECT_EQ(axis.to(), 200.0);
    axis.show(150.0, 160.0);
    EXPECT_EQ(axis.from(), 150.0);
    EXPECT_EQ(axis.to(), 160.0);

    // One made of no range keeps its own.
    const TimeAxis none(5.0, 5.0);
    EXPECT_EQ(none.from(), 0.0);
    EXPECT_EQ(none.to(), 1.0);
}

TEST(TimeAxisTest, APixelsTimeIsOfThePlotsWidthOnceDrawn) {
    TimeAxis axis(0.0, 1000.0);
    // Until it is drawn, of the width it is told.
    EXPECT_DOUBLE_EQ(axis.seconds_per_pixel(500.0f), 2.0);
    EXPECT_DOUBLE_EQ(axis.seconds_per_pixel(0.0f), 1000.0); // a pixel at least

    HeadlessUi ui({1280, 720});
    plot_of(ui, axis, 800.0f);
    plot_of(ui, axis, 800.0f);

    // Of the plot's own width, short of the 800 by its axes' labels, whatever it is told.
    const double drawn = axis.seconds_per_pixel(500.0f);
    EXPECT_GT(drawn, 1000.0 / 800.0);
    EXPECT_LT(drawn, 1000.0 / 600.0);
    EXPECT_DOUBLE_EQ(axis.seconds_per_pixel(9999.0f), drawn);
}

TEST(TimeAxisTest, ThePlotShowsItsRangeAndItsTicks) {
    // 2026-11-08, 21:00 to 23:00.
    constexpr double NINE = 1'794'096'000.0 + 21 * 3600.0;
    TimeAxis axis(NINE, NINE + 2 * 3600.0);
    HeadlessUi ui({1280, 720});
    plot_of(ui, axis, 1200.0f);
    plot_of(ui, axis, 1200.0f);

    // Left as it was, as nothing moved it.
    EXPECT_DOUBLE_EQ(axis.from(), NINE);
    EXPECT_DOUBLE_EQ(axis.to(), NINE + 2 * 3600.0);
}
