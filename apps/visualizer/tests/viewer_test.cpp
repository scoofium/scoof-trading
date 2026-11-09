#include <gtest/gtest.h>

#include <chrono>
#include <string>
#include <thread>

#include "HeadlessUi.h"
#include "support/bar_files.h"
#include "visualizer/BarRequest.h"
#include "visualizer/BarSource.h"
#include "visualizer/Viewer.h"

namespace {
    using namespace scoof::visualizer;
    using scoof::ui::test::HeadlessUi;
    using scoof::visualizer::test::BTC_MINUTES;
    using scoof::visualizer::test::TempData;

    BarRequest request_of(const std::filesystem::path& root) {
        return BarRequest{.data = root, .instrument = BTC_MINUTES.instrument_id(), .bars = BTC_MINUTES.spec()};
    }

    // Frames of `viewer` until it has shown its chart or why it has none, for some seconds at most.
    void frames_until_loaded(HeadlessUi& ui, Viewer& viewer) {
        const auto give_up = std::chrono::steady_clock::now() + std::chrono::seconds(20);
        while (!viewer.chart() && !viewer.error() && std::chrono::steady_clock::now() < give_up) {
            static_cast<void>(ui.frame([&] { viewer.draw(); })); // what it drew is looked at through the viewer
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        // And once more, of what it took.
        static_cast<void>(ui.frame([&] { viewer.draw(); }));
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

TEST(ViewerTest, TheBarsAreChartedOnceLoaded) {
    const TempData data;
    test::write_day(data.root(), 0, 1440);
    test::write_day(data.root(), 1, 600);
    HeadlessUi ui;
    Viewer viewer(request_of(data.root()));
    EXPECT_EQ(viewer.title(), "BTCUSDT-LINEAR.BYBIT 1-MINUTE-LAST");
    EXPECT_NE(viewer.status().find("loading"), std::string::npos) << viewer.status();

    frames_until_loaded(ui, viewer);

    ASSERT_TRUE(viewer.chart()) << viewer.status();
    EXPECT_FALSE(viewer.error());
    EXPECT_EQ(viewer.chart()->levels().candles().size(), 2040u);
    // The last of them shown at first, as minutes.
    EXPECT_EQ(viewer.chart()->shown().candle_span, 60.0);
    EXPECT_GT(viewer.chart()->shown().candles, 0u);
    EXPECT_NE(viewer.status().find("2040 bars of 2 days"), std::string::npos) << viewer.status();
    EXPECT_NE(viewer.status().find("candles of 1m"), std::string::npos) << viewer.status();
    EXPECT_NE(viewer.status().find("F shows all"), std::string::npos) << viewer.status();
}

TEST(ViewerTest, WhyThereIsNoChartIsShown) {
    const TempData data;
    HeadlessUi ui;
    Viewer viewer(request_of(data.root() / "nothing"));

    frames_until_loaded(ui, viewer);

    EXPECT_FALSE(viewer.chart());
    ASSERT_TRUE(viewer.error());
    EXPECT_EQ(viewer.error()->errc, VisualizerErrc::no_data);
    EXPECT_NE(viewer.status().find(viewer.error()->detail), std::string::npos) << viewer.status();
}
