#include <gtest/gtest.h>

#include <chrono>
#include <filesystem>
#include <format>
#include <fstream>
#include <random>
#include <string>

#include "model/bar/BarSpecification.h"
#include "model/domain/InstrumentId.h"
#include "store/StoreErrc.h"
#include "store/recording/AvailableBars.h"
#include "store/recording/BarHistoryLayout.h"
#include "store/recording/RecordingLayout.h"

namespace {
    using namespace scoof;
    using std::chrono::days;
    using std::chrono::sys_days;

    const InstrumentId BTC = *InstrumentId::from("BTCUSDT-LINEAR.BYBIT");
    const InstrumentId SWAP = *InstrumentId::from("BTC-USDT-SWAP.OKX");
    const BarSpecification MINUTES = *BarSpecification::from("1-MINUTE-LAST");
    const BarSpecification HOURS = *BarSpecification::from("1-HOUR-LAST");
    constexpr sys_days NOVEMBER_1{std::chrono::year(2026) / 11 / 1};

    // A file of that name, of nothing: only the names are read.
    void touch(const std::filesystem::path& file) {
        std::filesystem::create_directories(file.parent_path());
        std::ofstream(file) << "";
    }

    class AvailableBarsTest: public testing::Test {
    protected:
        void TearDown() override {
            std::filesystem::remove_all(root);
        }

        std::filesystem::path root = std::filesystem::temp_directory_path() / std::format("libstore_available_bars_{:08x}", std::random_device{}());
    };
}

TEST_F(AvailableBarsTest, EachInstrumentsBarsAreListedWithTheirDays) {
    for (const int day: {3, 0, 1}) {
        touch(store::bar_history_file(root, BTC, MINUTES, NOVEMBER_1 + days(day)));
    }
    touch(store::bar_history_file(root, BTC, HOURS, NOVEMBER_1));
    touch(store::bar_history_file(root, SWAP, MINUTES, NOVEMBER_1 + days(9)));

    const auto found = store::find_available_bars(root);

    ASSERT_TRUE(found) << found.error().detail;
    ASSERT_EQ(found->size(), 3u);
    // By instrument id, then by the bars' names.
    EXPECT_EQ((*found)[0].instrument, SWAP);
    EXPECT_EQ((*found)[0].days, 1u);
    EXPECT_EQ((*found)[1].instrument, BTC);
    EXPECT_EQ((*found)[1].bars, HOURS);
    EXPECT_EQ((*found)[2].bars, MINUTES);
    EXPECT_EQ((*found)[2].days, 3u);
    EXPECT_EQ((*found)[2].first, NOVEMBER_1);
    EXPECT_EQ((*found)[2].last, NOVEMBER_1 + days(3));
}

TEST_F(AvailableBarsTest, WhatIsNoDayOfBarsIsLeftAlone) {
    const auto day = store::bar_history_file(root, BTC, MINUTES, NOVEMBER_1);
    touch(day);
    // A day's second file is the same day.
    auto again = day;
    again.replace_filename(day.stem().string() + "-1.parquet");
    touch(again);
    // A day being written; a recording's trades; another instrument's bars in this one's
    // directory; bars of no specification; a file in the root; a directory of no instrument.
    auto part = store::bar_history_file(root, BTC, MINUTES, NOVEMBER_1 + days(1));
    part += ".part";
    touch(part);
    touch(store::recording_directory(root, BTC) / "BTCUSDT-LINEAR_trades_20261101_00.parquet");
    touch(store::recording_directory(root, BTC) / "ETHUSDT-LINEAR_bars_1-MINUTE-LAST_20261101_00.parquet");
    touch(store::recording_directory(root, BTC) / "BTCUSDT-LINEAR_bars_1-MINUTES-LAST_20261101_00.parquet");
    touch(root / "BTCUSDT-LINEAR_bars_1-MINUTE-LAST_20261101_00.parquet");
    touch(root / "notes" / "BTCUSDT-LINEAR_bars_1-MINUTE-LAST_20261101_00.parquet");
    // And a directory of an instrument with no bars at all.
    touch(store::recording_directory(root, SWAP) / "BTC-USDT-SWAP_trades_20261101_00.parquet");

    const auto found = store::find_available_bars(root);

    ASSERT_TRUE(found) << found.error().detail;
    ASSERT_EQ(found->size(), 1u);
    EXPECT_EQ((*found)[0].instrument, BTC);
    EXPECT_EQ((*found)[0].bars, MINUTES);
    EXPECT_EQ((*found)[0].days, 1u);
}

TEST_F(AvailableBarsTest, NoRootIsAFailureAndAnEmptyOneNoBars) {
    const auto none = store::find_available_bars(root);
    ASSERT_FALSE(none);
    EXPECT_EQ(none.error().errc, store::StoreErrc::open_failed);

    std::filesystem::create_directories(root);
    const auto empty = store::find_available_bars(root);
    ASSERT_TRUE(empty) << empty.error().detail;
    EXPECT_TRUE(empty->empty());
}
