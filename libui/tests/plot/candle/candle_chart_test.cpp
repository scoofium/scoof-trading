#include <gtest/gtest.h>

#include <algorithm>
#include <cstddef>
#include <string>
#include <vector>

#include <imgui.h>
#include <implot.h>
#include <implot_internal.h>

#include "support/HeadlessUi.h"
#include "ui/geometry/Size.h"
#include "ui/input/Key.h"
#include "ui/plot/candle/CandleChart.h"
#include "ui/plot/candle/CandleChartStyle.h"
#include "ui/plot/candle/CandleColumns.h"

namespace {
    using scoof::ui::CandleChart;
    using scoof::ui::CandleChartStyle;
    using scoof::ui::CandleColumns;
    using scoof::ui::Key;
    using scoof::ui::test::HeadlessUi;

    constexpr double MINUTE = 60.0;
    constexpr double START = 1'793'491'200.0; // 2026-11-01 00:00 UTC
    constexpr ImVec2 DISPLAY{1280, 720};
    constexpr scoof::ui::Size SIZE{DISPLAY.x, DISPLAY.y};

    // `count` minutes from START, the n-th of a price of 1000 + n % 500, its volume 1 + n % 7.
    CandleColumns minutes(const std::size_t count) {
        CandleColumns candles(MINUTE);
        candles.reserve(count);
        for (std::size_t n = 0; n < count; ++n) {
            const double price = 1000.0 + static_cast<double>(n % 500);
            EXPECT_TRUE(candles.add({.time = START + MINUTE * static_cast<double>(n), .open = price, .high = price + 2, .low = price - 1, .close = price + 1,
                                     .volume = 1.0 + static_cast<double>(n % 7)}));
        }
        return candles;
    }

    // Candles drawn at 2 pixels at the narrowest, which a minute is at the width the test
    // shows at first, so that what is drawn is of the candles given.
    CandleChartStyle narrow() {
        CandleChartStyle style;
        style.min_candle_pixels = 2.0;
        return style;
    }

    // The plot's rectangle on the screen, of the frame before.
    ImRect plot_rect;

    // A frame of `chart` filling a window the size of the display.
    void frame_of(HeadlessUi& ui, CandleChart& chart) {
        static_cast<void>(ui.frame([&] {
            ImGui::SetNextWindowPos({0, 0});
            ImGui::SetNextWindowSize(DISPLAY);
            if (ImGui::Begin("window", nullptr, ImGuiWindowFlags_NoDecoration)) {
                chart.draw();
                if (const ImPlotPlot* plot = ImPlot::GetPlot("chart")) {
                    plot_rect = plot->PlotRect;
                }
            }
            ImGui::End();
        })); // what was drawn is looked at through the chart
    }
}

TEST(CandleChartTest, TheLastCandlesAreShownAtFirst) {
    HeadlessUi ui(SIZE);
    CandleChart chart("chart", minutes(1000), narrow());
    frame_of(ui, chart);
    frame_of(ui, chart);

    const CandleChart::Shown& shown = chart.shown();
    EXPECT_EQ(shown.from, START + 700 * MINUTE);
    EXPECT_EQ(shown.to, START + 1000 * MINUTE);
    EXPECT_EQ(shown.candle_span, MINUTE);
    EXPECT_EQ(shown.candles, 300u);
    // Prices of what is shown only: candles 700 to 999 are of 1200 to 1499.
    EXPECT_EQ(shown.low, 1200.0 - 1);
    EXPECT_EQ(shown.high, 1499.0 + 2);
    EXPECT_GT(plot_rect.GetWidth(), 0.0f);
}

TEST(CandleChartTest, ZoomedOutItDrawsNoMoreCandlesThanItHasRoomFor) {
    HeadlessUi ui(SIZE);
    const CandleChartStyle style;
    CandleChart chart("chart", minutes(100 * 1440), style); // 100 days
    chart.show_all();
    frame_of(ui, chart);
    frame_of(ui, chart);

    const CandleChart::Shown& shown = chart.shown();
    EXPECT_EQ(shown.from, START);
    EXPECT_EQ(shown.to, START + 100 * 1440 * MINUTE);
    EXPECT_GE(shown.candle_span, 480 * MINUTE);
    // Each at least min_candle_pixels wide, but for those cut at the edges.
    EXPECT_LE(static_cast<double>(shown.candles), plot_rect.GetWidth() / style.min_candle_pixels + 2.0);
    EXPECT_GT(shown.candles, 10u);
}

TEST(CandleChartTest, TheCandleUnderTheMouseIsShown) {
    HeadlessUi ui(SIZE);
    CandleChart chart("chart", minutes(1000), narrow());
    frame_of(ui, chart);
    EXPECT_FALSE(chart.hovered());

    // The middle of the candle right of the plot's middle, of the 300 shown, rather than the
    // edge between two, a third of the way down, above the volumes.
    const float x = plot_rect.Min.x + plot_rect.GetWidth() * (0.5f + 0.5f / 300.0f);
    const ImVec2 mouse{x, plot_rect.Min.y + plot_rect.GetHeight() / 3.0f};
    ImGui::GetIO().AddMousePosEvent(mouse.x, mouse.y);
    frame_of(ui, chart);
    frame_of(ui, chart);

    ASSERT_TRUE(chart.hovered());
    const CandleChart::Shown& shown = chart.shown();
    const double time = shown.from + (shown.to - shown.from) * (mouse.x - plot_rect.Min.x) / plot_rect.GetWidth();
    EXPECT_EQ(chart.hovered()->time, START + 850 * MINUTE);
    EXPECT_LE(chart.hovered()->time, time);
    EXPECT_GT(chart.hovered()->time + MINUTE, time);
    EXPECT_EQ(chart.hovered()->volume, 1.0 + static_cast<double>(static_cast<std::size_t>((chart.hovered()->time - START) / MINUTE) % 7));
}

TEST(CandleChartTest, ARangeShownIsKeptUntilThePlotIsMoved) {
    HeadlessUi ui(SIZE);
    CandleChart chart("chart", minutes(1000), narrow());
    chart.show(START + 10 * MINUTE, START + 20 * MINUTE);
    frame_of(ui, chart);
    frame_of(ui, chart);

    EXPECT_EQ(chart.shown().from, START + 10 * MINUTE);
    EXPECT_EQ(chart.shown().to, START + 20 * MINUTE);
    EXPECT_EQ(chart.shown().candles, 10u);
    EXPECT_EQ(chart.shown().low, 1010.0 - 1);
    EXPECT_EQ(chart.shown().high, 1019.0 + 2);

    // An empty range is no range.
    chart.show(START, START);
    frame_of(ui, chart);
    EXPECT_EQ(chart.shown().from, START + 10 * MINUTE);
}

TEST(CandleChartTest, NoCandlesIsAnEmptyChart) {
    HeadlessUi ui(SIZE);
    CandleChart chart("chart", CandleColumns(MINUTE));
    chart.show_all();
    frame_of(ui, chart);
    frame_of(ui, chart);

    EXPECT_EQ(chart.shown().candles, 0u);
    EXPECT_FALSE(chart.hovered());
}

namespace {
    // Presses `key` for a frame, and lets it go the next.
    void press(HeadlessUi& ui, CandleChart& chart, const Key key) {
        ui.key(key, true);
        frame_of(ui, chart);
        ui.key(key, false);
        frame_of(ui, chart);
    }

    void hover_the_plot(HeadlessUi& ui, CandleChart& chart) {
        frame_of(ui, chart);
        ImGui::GetIO().AddMousePosEvent(plot_rect.GetCenter().x, plot_rect.GetCenter().y);
        frame_of(ui, chart);
    }
}

TEST(CandleChartTest, TheFitKeyShowsAllOfTheCandles) {
    HeadlessUi ui(SIZE);
    CandleChart chart("chart", minutes(1000), narrow());
    hover_the_plot(ui, chart);
    ASSERT_EQ(chart.shown().from, START + 700 * MINUTE);

    press(ui, chart, Key::f);

    EXPECT_EQ(chart.shown().from, START);
    EXPECT_EQ(chart.shown().to, START + 1000 * MINUTE);
}

TEST(CandleChartTest, TheFitKeyIsTheStylesOrNone) {
    HeadlessUi ui(SIZE);
    CandleChartStyle style = narrow();
    style.fit_key = Key::home;
    CandleChart chart("chart", minutes(1000), style);
    hover_the_plot(ui, chart);

    press(ui, chart, Key::f);
    EXPECT_EQ(chart.shown().from, START + 700 * MINUTE);
    press(ui, chart, Key::home);
    EXPECT_EQ(chart.shown().from, START);

    style.fit_key = Key::none;
    CandleChart keyless("keyless", minutes(1000), style);
    hover_the_plot(ui, keyless);
    press(ui, keyless, Key::f);
    press(ui, keyless, Key::home);
    EXPECT_EQ(keyless.shown().from, START + 700 * MINUTE);
}

TEST(CandleChartTest, TheFitKeyIsNotTheChartsWhileAnotherWindowHasTheMouseAndTheFocus) {
    HeadlessUi ui(SIZE);
    CandleChart chart("chart", minutes(1000), narrow());
    // The chart in the left half, another window in the right, focused, under the mouse.
    const auto both = [&] {
        static_cast<void>(ui.frame([&] {
            ImGui::SetNextWindowPos({0, 0});
            ImGui::SetNextWindowSize({DISPLAY.x / 2, DISPLAY.y});
            if (ImGui::Begin("window", nullptr, ImGuiWindowFlags_NoDecoration)) {
                chart.draw();
            }
            ImGui::End();
            ImGui::SetNextWindowPos({DISPLAY.x / 2, 0});
            ImGui::SetNextWindowSize({DISPLAY.x / 2, DISPLAY.y});
            ImGui::SetNextWindowFocus();
            if (ImGui::Begin("other", nullptr, ImGuiWindowFlags_NoDecoration)) {
                ImGui::TextUnformatted("other");
            }
            ImGui::End();
        })); // what was drawn is looked at through the chart
    };
    ImGui::GetIO().AddMousePosEvent(DISPLAY.x * 0.75f, DISPLAY.y / 2);
    both();
    both();

    ui.key(Key::f, true);
    both();
    ui.key(Key::f, false);
    both();

    EXPECT_EQ(chart.shown().from, START + 700 * MINUTE);
}

TEST(CandleChartTest, TheTimeAxisIsLabelledAsTimeTicksSays) {
    HeadlessUi ui(SIZE);
    CandleChart chart("chart", minutes(1000), narrow());
    std::vector<std::string> labels;
    // Candles 700 to 999 shown: 11:40 to 16:40 of November 1st.
    for (int frame = 0; frame < 3; ++frame) {
        static_cast<void>(ui.frame([&] {
            ImGui::SetNextWindowPos({0, 0});
            ImGui::SetNextWindowSize(DISPLAY);
            if (ImGui::Begin("window", nullptr, ImGuiWindowFlags_NoDecoration)) {
                chart.draw();
                if (ImPlotPlot* plot = ImPlot::GetPlot("chart")) {
                    labels.clear();
                    ImPlotTicker& ticker = plot->Axes[ImAxis_X1].Ticker;
                    for (int i = 0; i < ticker.TickCount(); ++i) {
                        labels.emplace_back(ticker.GetText(i));
                    }
                }
            }
            ImGui::End();
        }));
    }

    ASSERT_FALSE(labels.empty());
    EXPECT_NE(std::ranges::find(labels, "12:00"), labels.end());
    for (const std::string& label: labels) {
        EXPECT_FALSE(label.starts_with("--")) << label; // as ImPlot's ISO 8601 days are
        EXPECT_EQ(label.size(), 5u) << label;           // times of a day, none a date
    }
}
