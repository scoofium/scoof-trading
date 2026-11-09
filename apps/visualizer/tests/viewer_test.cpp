#include <gtest/gtest.h>

#include <chrono>
#include <filesystem>
#include <format>
#include <string>
#include <thread>

#include <imgui.h>
#include <imgui_internal.h>

#include "HeadlessUi.h"
#include "support/bar_files.h"
#include "visualizer/BarRequest.h"
#include "visualizer/BarSource.h"
#include "visualizer/ChartSession.h"
#include "visualizer/Viewer.h"
#include "visualizer/ViewerSettings.h"

namespace {
    using namespace scoof::visualizer;
    using scoof::ui::test::HeadlessUi;
    using scoof::visualizer::test::BTC_MINUTES;
    using scoof::visualizer::test::TempData;

    BarRequest request_of(const std::filesystem::path& root) {
        return BarRequest{.data = root, .instrument = BTC_MINUTES.instrument_id(), .bars = BTC_MINUTES.spec()};
    }

    // Frames of what `draw` draws until `loaded` says it is, for some seconds at most, and once more.
    template<typename Draw, typename Loaded>
    void frames_until(HeadlessUi& ui, const Draw& draw, const Loaded& loaded) {
        const auto give_up = std::chrono::steady_clock::now() + std::chrono::seconds(20);
        while (!loaded() && std::chrono::steady_clock::now() < give_up) {
            static_cast<void>(ui.frame(draw)); // what it drew is looked at through what drew it
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        static_cast<void>(ui.frame(draw));
    }

    // Frames of a session in a window, until it has its chart or why it has none.
    void frames_until_loaded(HeadlessUi& ui, ChartSession& session) {
        const auto draw = [&] {
            ImGui::SetNextWindowPos({0, 0});
            ImGui::SetNextWindowSize({1280, 720});
            if (ImGui::Begin("chart")) {
                session.draw();
            }
            ImGui::End();
        };
        frames_until(ui, draw, [&] { return session.chart() != nullptr || session.error().has_value(); });
    }

    // Frames of the viewer, until what it shows has its chart or why it has none.
    void frames_until_loaded(HeadlessUi& ui, Viewer& viewer) {
        frames_until(ui, [&] { viewer.draw(); }, [&] { return viewer.session() && (viewer.session()->chart() || viewer.session()->error()); });
    }

    void frames(HeadlessUi& ui, Viewer& viewer, const int count) {
        for (int frame = 0; frame < count; ++frame) {
            static_cast<void>(ui.frame([&] { viewer.draw(); })); // looked at through the viewer
        }
    }

    const scoof::InstrumentId ETH = *scoof::InstrumentId::from("ETHUSDT-LINEAR.BYBIT");
    const scoof::BarSpecification HOURS = *scoof::BarSpecification::from("1-HOUR-LAST");

    // Bars of three: BTC's minutes, of two days, and its hours, and ETH's minutes, of none.
    void write_three(const std::filesystem::path& root) {
        test::write_day(root, 0, 1440);
        test::write_day(root, 1, 600);
        test::write_bars(scoof::store::bar_history_file(root, BTC_MINUTES.instrument_id(), HOURS, test::NOVEMBER_1), {});
        test::write_bars(scoof::store::bar_history_file(root, ETH, BTC_MINUTES.spec(), test::NOVEMBER_1), {});
    }
}

TEST(BarSourceTest, TheCandlesAreGivenOnceTheyAreLoaded) {
    const TempData data;
    test::write_day(data.root(), 0, 100);
    BarSource source(request_of(data.root()));

    const auto give_up = std::chrono::steady_clock::now() + std::chrono::seconds(20);
    std::optional<BarSource::Result> result;
    while (!result && std::chrono::steady_clock::now() < give_up) {
        result = source.take();
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }

    ASSERT_TRUE(result);
    ASSERT_TRUE(*result) << (*result).error().detail;
    EXPECT_EQ((*result)->candles.size(), 100u);
    EXPECT_EQ(source.bars_read(), 100u);
    EXPECT_FALSE(source.take()); // given once
}

TEST(BarSourceTest, ItCanBeDestroyedWhileItLoads) {
    const TempData data;
    for (int day = 0; day < 20; ++day) {
        test::write_day(data.root(), day, 1440);
    }
    // Stopped, and its thread joined, however far it got.
    const BarSource source(request_of(data.root()));
}

TEST(ChartSessionTest, TheBarsAreChartedOnceLoaded) {
    const TempData data;
    test::write_day(data.root(), 0, 1440);
    test::write_day(data.root(), 1, 600);
    HeadlessUi ui;
    ChartSession session(request_of(data.root()));
    EXPECT_EQ(session.title(), "BTCUSDT-LINEAR.BYBIT 1-MINUTE-LAST");
    EXPECT_NE(session.status().find("loading"), std::string::npos) << session.status();

    frames_until_loaded(ui, session);

    ASSERT_TRUE(session.chart()) << session.status();
    EXPECT_FALSE(session.error());
    EXPECT_EQ(session.chart()->levels().candles().size(), 2040u);
    // The last of them shown at first, as minutes.
    EXPECT_EQ(session.chart()->shown().candle_span, 60.0);
    EXPECT_GT(session.chart()->shown().candles, 0u);
    EXPECT_NE(session.status().find("2040 bars of 2 days"), std::string::npos) << session.status();
    EXPECT_NE(session.status().find("candles of 1m"), std::string::npos) << session.status();
    EXPECT_NE(session.status().find("F shows all"), std::string::npos) << session.status();
}

TEST(ChartSessionTest, WhyThereIsNoChartIsShown) {
    const TempData data;
    HeadlessUi ui;
    ChartSession session(request_of(data.root() / "nothing"));

    frames_until_loaded(ui, session);

    EXPECT_FALSE(session.chart());
    ASSERT_TRUE(session.error());
    EXPECT_EQ(session.error()->errc, VisualizerErrc::no_data);
    EXPECT_NE(session.status().find(session.error()->detail), std::string::npos) << session.status();
}

TEST(ViewerTest, TheBarsUnderTheDataDirectoryAreListedAndNoneShown) {
    const TempData data;
    write_three(data.root());
    HeadlessUi ui;
    Viewer viewer(ViewerSettings{.data = data.root()});

    ASSERT_EQ(viewer.available().size(), 3u);
    EXPECT_EQ(viewer.available()[0].instrument, BTC_MINUTES.instrument_id());
    EXPECT_EQ(viewer.available()[0].bars, HOURS); // "1-HOUR-LAST" before "1-MINUTE-LAST"
    EXPECT_EQ(viewer.available()[1].bars, BTC_MINUTES.spec());
    EXPECT_EQ(viewer.available()[1].days, 2u);
    EXPECT_EQ(viewer.available()[2].instrument, ETH);
    EXPECT_FALSE(viewer.scan_error());
    frames(ui, viewer, 3);
    EXPECT_FALSE(viewer.session());
    EXPECT_NE(viewer.status().find("bars of 2 instruments under"), std::string::npos) << viewer.status();
    EXPECT_NE(viewer.status().find("choose one"), std::string::npos) << viewer.status();
}

TEST(ViewerTest, TheInstrumentsAreAlongTheLeftAndTheChartTakesTheRest) {
    const TempData data;
    write_three(data.root());
    HeadlessUi ui({1280, 720});
    Viewer viewer(ViewerSettings{.data = data.root()});
    frames(ui, viewer, 3);

    const ImGuiWindow* instruments = ImGui::FindWindowByName(Viewer::INSTRUMENTS_WINDOW);
    const ImGuiWindow* chart = ImGui::FindWindowByName(std::format("Chart{}", Viewer::CHART_ID).c_str());
    ASSERT_NE(instruments, nullptr);
    ASSERT_NE(chart, nullptr);
    EXPECT_NE(instruments->DockNode, nullptr);
    EXPECT_NE(chart->DockNode, nullptr);
    EXPECT_FLOAT_EQ(instruments->Pos.x, 0.0f);
    EXPECT_NEAR(chart->Pos.x, 1280.0f * 0.22f, 2.0f);
    EXPECT_NEAR(chart->Pos.x + chart->Size.x, 1280.0f, 1.0f);
}

TEST(ViewerTest, ClickingARowShowsItsBars) {
    const TempData data;
    write_three(data.root());
    HeadlessUi ui({1280, 720});
    Viewer viewer(ViewerSettings{.data = data.root()});
    frames(ui, viewer, 3);
    const ImGuiWindow* instruments = ImGui::FindWindowByName(Viewer::INSTRUMENTS_WINDOW);
    ASSERT_NE(instruments, nullptr);
    const ImRect panel = instruments->Rect();

    // Down the panel, a click at each step, until one shows something: the first row's.
    ImGuiIO& io = ImGui::GetIO();
    for (float y = panel.Min.y; y < panel.Max.y && !viewer.session(); y += 4.0f) {
        io.AddMousePosEvent(panel.GetCenter().x, y);
        frames(ui, viewer, 1);
        io.AddMouseButtonEvent(ImGuiMouseButton_Left, true);
        frames(ui, viewer, 1);
        io.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
        frames(ui, viewer, 1);
    }

    ASSERT_TRUE(viewer.session());
    EXPECT_EQ(viewer.session()->request().instrument, BTC_MINUTES.instrument_id());
    EXPECT_EQ(viewer.session()->request().bars, HOURS);
    EXPECT_EQ(viewer.session()->request().data, data.root());
}

TEST(ViewerTest, BarsOpenedAreShownAndOthersReplaceThem) {
    const TempData data;
    write_three(data.root());
    HeadlessUi ui;
    Viewer viewer(ViewerSettings{.data = data.root(), .from = test::NOVEMBER_1});

    viewer.open(BTC_MINUTES.instrument_id(), BTC_MINUTES.spec());
    frames_until_loaded(ui, viewer);
    ASSERT_TRUE(viewer.session());
    ASSERT_TRUE(viewer.session()->chart()) << viewer.status();
    EXPECT_EQ(viewer.session()->chart()->levels().candles().size(), 2040u);
    EXPECT_EQ(viewer.session()->request().from, test::NOVEMBER_1); // of the days asked for
    EXPECT_NE(viewer.status().find("BTCUSDT-LINEAR.BYBIT 1-MINUTE-LAST"), std::string::npos) << viewer.status();

    viewer.open(ETH, BTC_MINUTES.spec());
    frames_until_loaded(ui, viewer);
    ASSERT_TRUE(viewer.session());
    EXPECT_EQ(viewer.session()->request().instrument, ETH);
    ASSERT_TRUE(viewer.session()->chart()) << viewer.status();
    EXPECT_EQ(viewer.session()->chart()->levels().candles().size(), 0u); // a day with no bars
}

TEST(ViewerTest, NoDataDirectoryIsSaid) {
    const TempData data;
    HeadlessUi ui;
    Viewer viewer(ViewerSettings{.data = data.root() / "nothing"});
    frames(ui, viewer, 2);

    EXPECT_TRUE(viewer.available().empty());
    ASSERT_TRUE(viewer.scan_error());
    EXPECT_EQ(viewer.scan_error()->errc, VisualizerErrc::no_data);
    EXPECT_EQ(viewer.status(), viewer.scan_error()->detail);

    // Once there are bars, a rescan lists them.
    test::write_day(data.root() / "nothing", 0, 10);
    viewer.rescan();
    EXPECT_FALSE(viewer.scan_error());
    EXPECT_EQ(viewer.available().size(), 1u);
}
