#include <gtest/gtest.h>

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <stop_token>
#include <string>

#include "store/recording/BarHistoryLayout.h"
#include "support/bar_files.h"
#include "ui/plot/candle/Candle.h"
#include "visualizer/bars/BarCandles.h"
#include "visualizer/bars/BarRequest.h"
#include "visualizer/load/LoadProgress.h"

namespace {
    using namespace scoof;
    using namespace scoof::visualizer;
    using visualizer::test::BTC_MINUTES;
    using visualizer::test::NOVEMBER_1;
    using visualizer::test::TempData;

    constexpr double NOVEMBER_1_SECONDS = 1'793'491'200.0;

    BarRequest request_of(const std::filesystem::path& root) {
        return BarRequest{.data = root, .instrument = BTC_MINUTES.instrument_id(), .bars = BTC_MINUTES.spec()};
    }

    [[nodiscard]]
    std::expected<LoadedCandles, VisualizerError> load(const BarRequest& request) {
        LoadProgress progress;
        auto loaded = load_candles(request, std::stop_token(), progress);
        if (loaded) {
            EXPECT_EQ(progress.count(), loaded->candles.size() + loaded->refused);
        }
        return loaded;
    }
}

TEST(BarCandlesTest, ABarIsACandleOpeningASpanBeforeItClosed) {
    const ui::Candle candle = candle_of(test::minute_bar(NOVEMBER_1, 2));

    EXPECT_EQ(candle.time, NOVEMBER_1_SECONDS + 120.0);
    EXPECT_DOUBLE_EQ(candle.open, 67002.0);
    EXPECT_DOUBLE_EQ(candle.high, 67002.5);
    EXPECT_DOUBLE_EQ(candle.low, 67001.5);
    EXPECT_DOUBLE_EQ(candle.close, 67002.2);
    EXPECT_DOUBLE_EQ(candle.volume, 3.5);
}

TEST(BarCandlesTest, EveryDayOfTheBarsIsLoadedInOrder) {
    const TempData data;
    test::write_day(data.root(), 1, 3);
    test::write_day(data.root(), 0, 1440);
    test::write_day(data.root(), 2, 0); // a day the venue had none of

    const auto loaded = load(request_of(data.root()));

    ASSERT_TRUE(loaded) << loaded.error().detail;
    EXPECT_EQ(loaded->days, 3u);
    EXPECT_EQ(loaded->refused, 0u);
    EXPECT_TRUE(loaded->incomplete.empty());
    ASSERT_EQ(loaded->candles.size(), 1443u);
    EXPECT_EQ(loaded->candles.span(), 60.0);
    EXPECT_EQ(loaded->candles.time().front(), NOVEMBER_1_SECONDS);
    EXPECT_EQ(loaded->candles.time().back(), NOVEMBER_1_SECONDS + 86400.0 + 120.0);
}

TEST(BarCandlesTest, OnlyTheDaysAskedForAreLoaded) {
    const TempData data;
    for (int day = 0; day < 5; ++day) {
        test::write_day(data.root(), day, 10);
    }
    BarRequest request = request_of(data.root());
    request.from = NOVEMBER_1 + std::chrono::days(1);
    request.to = NOVEMBER_1 + std::chrono::days(3);

    const auto loaded = load(request);

    ASSERT_TRUE(loaded) << loaded.error().detail;
    EXPECT_EQ(loaded->days, 3u);
    ASSERT_EQ(loaded->candles.size(), 30u);
    EXPECT_EQ(loaded->candles.time().front(), NOVEMBER_1_SECONDS + 86400.0);
    EXPECT_EQ(loaded->candles.time().back(), NOVEMBER_1_SECONDS + 3 * 86400.0 + 9 * 60.0);
}

TEST(BarCandlesTest, ADaysSecondFileGivesNoCandlesTwice) {
    const TempData data;
    test::write_day(data.root(), 0, 10);
    // A day's file after the first, as "-1" names it: the same minutes again.
    auto again = store::bar_history_file(data.root(), BTC_MINUTES.instrument_id(), BTC_MINUTES.spec(), NOVEMBER_1);
    again.replace_filename(again.stem().string() + "-1.parquet");
    test::write_bars(again, {test::minute_bar(NOVEMBER_1, 3), test::minute_bar(NOVEMBER_1, 20)});
    // And a day being written, which is left out.
    auto part = store::bar_history_file(data.root(), BTC_MINUTES.instrument_id(), BTC_MINUTES.spec(), NOVEMBER_1 + std::chrono::days(1));
    part += ".part";
    test::write_bars(part, {test::minute_bar(NOVEMBER_1 + std::chrono::days(1), 0)});

    const auto loaded = load(request_of(data.root()));

    ASSERT_TRUE(loaded) << loaded.error().detail;
    EXPECT_EQ(loaded->days, 2u);
    EXPECT_EQ(loaded->candles.size(), 11u); // ten, and minute 20
    EXPECT_EQ(loaded->refused, 1u);         // minute 3 again
    EXPECT_EQ(loaded->incomplete.size(), 1u);
}

TEST(BarCandlesTest, NoFileOfTheBarsIsNoData) {
    const TempData data;
    // None at all: no directory of the instrument.
    const auto none = load(request_of(data.root()));
    ASSERT_FALSE(none);
    EXPECT_EQ(none.error().errc, VisualizerErrc::no_data);

    // Its directory, but of other bars.
    test::write_bars(store::bar_history_file(data.root(), BTC_MINUTES.instrument_id(), *BarSpecification::from("1-HOUR-LAST"), NOVEMBER_1), {});
    const auto other = load(request_of(data.root()));
    ASSERT_FALSE(other);
    EXPECT_EQ(other.error().errc, VisualizerErrc::no_data);
    EXPECT_NE(other.error().detail.find("BTCUSDT-LINEAR_bars_1-MINUTE-LAST"), std::string::npos) << other.error().detail;
}

TEST(BarCandlesTest, AFileThatIsNoneOfBarsFailsTheLoad) {
    const TempData data;
    const auto file = store::bar_history_file(data.root(), BTC_MINUTES.instrument_id(), BTC_MINUTES.spec(), NOVEMBER_1);
    std::filesystem::create_directories(file.parent_path());
    std::ofstream(file) << "not parquet";

    const auto loaded = load(request_of(data.root()));

    ASSERT_FALSE(loaded);
    EXPECT_EQ(loaded.error().errc, VisualizerErrc::read_failed);
}

TEST(BarCandlesTest, AStopAskedForStopsTheLoad) {
    const TempData data;
    test::write_day(data.root(), 0, 10);
    std::stop_source stop;
    stop.request_stop();
    LoadProgress progress;

    const auto loaded = load_candles(request_of(data.root()), stop.get_token(), progress);

    ASSERT_FALSE(loaded);
    EXPECT_EQ(loaded.error().errc, VisualizerErrc::cancelled);
}
