#include <gtest/gtest.h>

#include <chrono>
#include <filesystem>
#include <format>
#include <string>
#include <thread>
#include <vector>

#include "HeadlessUi.h"
#include "support/bar_files.h"
#include "ui/widget/Panel.h"
#include "visualizer/bars/BarRequest.h"
#include "visualizer/view/ChartSession.h"
#include "visualizer/view/Viewer.h"
#include "visualizer/view/ViewerSettings.h"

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
            ui.fill_display_with_next_window();
            if (const scoof::ui::Panel panel{"chart"}) {
                session.draw();
            }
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

TEST(ChartSessionTest, TheLoadIsTakenThoughTheChartIsNotDrawn) {
    const TempData data;
    test::write_day(data.root(), 0, 10);
    ChartSession session(request_of(data.root()));

    // As of a chart behind another tab: updated each frame, never drawn.
    const auto give_up = std::chrono::steady_clock::now() + std::chrono::seconds(20);
    while (!session.chart() && std::chrono::steady_clock::now() < give_up) {
        session.update();
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }

    ASSERT_TRUE(session.chart()) << session.status();
    EXPECT_NE(session.status().find("10 bars of 1 days"), std::string::npos) << session.status();
}

TEST(ChartSessionTest, ItCanBeDestroyedWhileItLoads) {
    const TempData data;
    for (int day = 0; day < 20; ++day) {
        test::write_day(data.root(), day, 1440);
    }
    // Its load stopped, and its thread joined, however far it got.
    const ChartSession session(request_of(data.root()));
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

TEST(ViewerTest, TheFilterIsOfTheWholeRow) {
    const TempData data;
    write_three(data.root());
    test::write_bars(scoof::store::bar_history_file(data.root(), *scoof::InstrumentId::from("BTC-USDT-SWAP.OKX"), HOURS, test::NOVEMBER_1), {});
    Viewer viewer(ViewerSettings{.data = data.root()});
    const auto listed = [&viewer] {
        std::vector<std::string> rows;
        for (const auto* bars: viewer.listed()) {
            rows.push_back(std::format("{} {}", bars->instrument.value(), bars->bars.to_string()));
        }
        return rows;
    };
    ASSERT_EQ(listed().size(), 4u);

    // A word of either column.
    viewer.set_filter("ETH");
    EXPECT_EQ(listed(), (std::vector<std::string>{"ETHUSDT-LINEAR.BYBIT 1-MINUTE-LAST"}));
    viewer.set_filter("HOUR");
    EXPECT_EQ(listed(), (std::vector<std::string>{"BTC-USDT-SWAP.OKX 1-HOUR-LAST", "BTCUSDT-LINEAR.BYBIT 1-HOUR-LAST"}));
    // A word that must be in neither: the bars of a swap, whatever their bars are called.
    viewer.set_filter("-SWAP");
    EXPECT_EQ(listed(), (std::vector<std::string>{"BTCUSDT-LINEAR.BYBIT 1-HOUR-LAST", "BTCUSDT-LINEAR.BYBIT 1-MINUTE-LAST", "ETHUSDT-LINEAR.BYBIT 1-MINUTE-LAST"}));
    viewer.set_filter("BTC,-MINUTE");
    EXPECT_EQ(listed(), (std::vector<std::string>{"BTC-USDT-SWAP.OKX 1-HOUR-LAST", "BTCUSDT-LINEAR.BYBIT 1-HOUR-LAST"}));
    viewer.set_filter("");
    EXPECT_EQ(listed().size(), 4u);
}

TEST(ViewerTest, TheInstrumentsAreAlongTheLeftAndTheChartTakesTheRest) {
    const TempData data;
    write_three(data.root());
    HeadlessUi ui({1280, 720});
    Viewer viewer(ViewerSettings{.data = data.root()});
    frames(ui, viewer, 3);

    const std::string chart_window = std::format("Chart{}", Viewer::CHART_ID);
    const auto instruments = ui.window_rect(Viewer::INSTRUMENTS_WINDOW);
    const auto chart = ui.window_rect(chart_window);
    ASSERT_TRUE(instruments);
    ASSERT_TRUE(chart);
    EXPECT_TRUE(ui.is_docked(Viewer::INSTRUMENTS_WINDOW));
    EXPECT_TRUE(ui.is_docked(chart_window));
    EXPECT_FLOAT_EQ(instruments->x, 0.0f);
    EXPECT_NEAR(chart->x, 1280.0f * 0.22f, 2.0f);
    EXPECT_NEAR(chart->right(), 1280.0f, 1.0f);
}

TEST(ViewerTest, ClickingARowShowsItsBars) {
    const TempData data;
    write_three(data.root());
    HeadlessUi ui({1280, 720});
    Viewer viewer(ViewerSettings{.data = data.root()});
    frames(ui, viewer, 3);
    const auto panel = ui.window_rect(Viewer::INSTRUMENTS_WINDOW);
    ASSERT_TRUE(panel);

    // Down the panel, a click at each step, until one shows something: the first row's.
    for (float y = panel->y; y < panel->bottom() && !viewer.session(); y += 4.0f) {
        ui.move_mouse(panel->x + panel->width / 2, y);
        frames(ui, viewer, 1);
        ui.mouse_button(true);
        frames(ui, viewer, 1);
        ui.mouse_button(false);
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
