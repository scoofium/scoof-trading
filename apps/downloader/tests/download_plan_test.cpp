// Tests for plan_download(): which days of which bars are left to fetch.

#include <gtest/gtest.h>

#include <chrono>
#include <filesystem>
#include <format>
#include <fstream>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "cli/OptionErrc.h"
#include "downloader/DownloadPlan.h"
#include "downloader/DownloaderOptions.h"
#include "model/bar/BarSpecification.h"
#include "model/bar/BarType.h"

namespace {
    using namespace std::chrono;
    using scoof::BarSpecification;
    using scoof::cli::OptionErrc;
    using scoof::downloader::DownloaderOptions;
    using scoof::downloader::DownloadPlan;
    using scoof::downloader::plan_download;

    constexpr std::string_view BTC = "BTCUSDT-LINEAR.BYBIT";
    constexpr std::string_view ETH = "ETHUSDT-LINEAR.BYBIT";
    constexpr std::string_view MINUTE_BARS = "1-MINUTE-LAST";
    constexpr std::string_view HOUR_BARS = "1-HOUR-LAST";
    constexpr sys_days TODAY = 2026y / November / 5d;

    class DownloadPlanTest: public testing::Test {
    protected:
        void SetUp() override {
            root = std::filesystem::temp_directory_path() / std::format("scoof_download_plan_{}", testing::UnitTest::GetInstance()->current_test_info()->name());
            std::filesystem::remove_all(root);
        }

        void TearDown() override {
            std::filesystem::remove_all(root);
        }

        // Options that ask for the days from `from` through `to`, into `root`.
        [[nodiscard]]
        DownloaderOptions days(const sys_days from, const std::optional<sys_days> to) const {
            DownloaderOptions options;
            options.from = from;
            options.to = to;
            options.out = root;
            return options;
        }

        // Puts a file at `path`, under `root`.
        void file_at(const std::filesystem::path& path) const {
            std::filesystem::create_directories((root / path).parent_path());
            std::ofstream(root / path) << "parquet";
        }

        std::filesystem::path root;
    };

    std::vector<sys_days> days_of(const DownloadPlan& plan) {
        std::vector<sys_days> out;
        for (const auto& day: plan.days) {
            out.push_back(day.day);
        }
        return out;
    }
}

TEST_F(DownloadPlanTest, EachDayGoesToAFileOfItsOwn) {
    const auto plan = plan_download(days(2026y / October / 1d, 2026y / October / 2d), BTC, TODAY);
    ASSERT_TRUE(plan) << plan.error().detail;

    ASSERT_EQ(plan->days.size(), 2u);
    EXPECT_EQ(plan->days[0].bar_type.to_string(), "BTCUSDT-LINEAR.BYBIT-1-MINUTE-LAST-EXTERNAL");
    EXPECT_EQ(plan->days[0].day, sys_days(2026y / October / 1d));
    EXPECT_EQ(plan->days[0].file, root / "BTCUSDT-LINEAR.BYBIT" / "BTCUSDT-LINEAR_bars_1-MINUTE-LAST_20261001_00.parquet");
    EXPECT_EQ(plan->days[1].day, sys_days(2026y / October / 2d));
    EXPECT_EQ(plan->days[1].file, root / "BTCUSDT-LINEAR.BYBIT" / "BTCUSDT-LINEAR_bars_1-MINUTE-LAST_20261002_00.parquet");
    EXPECT_EQ(plan->already, 0u);
    EXPECT_EQ(plan->last, sys_days(2026y / October / 2d));
}

TEST_F(DownloadPlanTest, GoesByInstrumentThenBarsThenDay) {
    auto options = days(2026y / October / 1d, 2026y / October / 2d);
    options.instruments = {std::string(ETH), std::string(BTC)};
    options.bars = {*BarSpecification::from(HOUR_BARS), *BarSpecification::from(MINUTE_BARS)};

    const auto plan = plan_download(options, "UNUSED.BYBIT", TODAY);
    ASSERT_TRUE(plan) << plan.error().detail;

    std::vector<std::string> order;
    for (const auto& day: plan->days) {
        order.push_back(std::format("{} {:%d}", day.bar_type.to_string(), day.day));
    }
    EXPECT_EQ(order, (std::vector<std::string>{
                         "ETHUSDT-LINEAR.BYBIT-1-HOUR-LAST-EXTERNAL 01",
                         "ETHUSDT-LINEAR.BYBIT-1-HOUR-LAST-EXTERNAL 02",
                         "ETHUSDT-LINEAR.BYBIT-1-MINUTE-LAST-EXTERNAL 01",
                         "ETHUSDT-LINEAR.BYBIT-1-MINUTE-LAST-EXTERNAL 02",
                         "BTCUSDT-LINEAR.BYBIT-1-HOUR-LAST-EXTERNAL 01",
                         "BTCUSDT-LINEAR.BYBIT-1-HOUR-LAST-EXTERNAL 02",
                         "BTCUSDT-LINEAR.BYBIT-1-MINUTE-LAST-EXTERNAL 01",
                         "BTCUSDT-LINEAR.BYBIT-1-MINUTE-LAST-EXTERNAL 02",
                     }));
}

TEST_F(DownloadPlanTest, CrossesMonthsAndLeapDays) {
    const auto plan = plan_download(days(2024y / February / 28d, 2024y / March / 1d), BTC, TODAY);
    ASSERT_TRUE(plan) << plan.error().detail;
    EXPECT_EQ(days_of(*plan), (std::vector<sys_days>{2024y / February / 28d, 2024y / February / 29d, 2024y / March / 1d}));
}

TEST_F(DownloadPlanTest, OneDayIsOneFile) {
    const auto plan = plan_download(days(2026y / October / 1d, 2026y / October / 1d), BTC, TODAY);
    ASSERT_TRUE(plan) << plan.error().detail;
    EXPECT_EQ(days_of(*plan), (std::vector<sys_days>{2026y / October / 1d}));
}

TEST_F(DownloadPlanTest, StopsAtTheLastDayOver) {
    // Without a last day, and with one not over yet: yesterday either way.
    for (const std::optional<sys_days> to: {std::optional<sys_days>{}, std::optional<sys_days>(TODAY), std::optional<sys_days>(sys_days(2030y / January / 1d))}) {
        const auto plan = plan_download(days(2026y / November / 3d, to), BTC, TODAY);
        ASSERT_TRUE(plan) << plan.error().detail;
        EXPECT_EQ(days_of(*plan), (std::vector<sys_days>{2026y / November / 3d, 2026y / November / 4d}));
        EXPECT_EQ(plan->last, sys_days(2026y / November / 4d));
    }
}

TEST_F(DownloadPlanTest, RefusesWhenNoDayAskedForIsOverYet) {
    for (const sys_days from: {TODAY, sys_days(2026y / November / 6d)}) {
        const auto plan = plan_download(days(from, std::nullopt), BTC, TODAY);
        ASSERT_FALSE(plan);
        EXPECT_EQ(plan.error().errc, OptionErrc::invalid_value);
    }
    EXPECT_EQ(plan_download(days(TODAY, std::nullopt), BTC, TODAY).error().detail, "--from 2026-11-05: that day is not over yet, and the last that is is 2026-11-04");
}

TEST_F(DownloadPlanTest, ADayWithItsFileIsNotFetchedAgain) {
    file_at(std::filesystem::path(BTC) / "BTCUSDT-LINEAR_bars_1-MINUTE-LAST_20261002_00.parquet");

    const auto plan = plan_download(days(2026y / October / 1d, 2026y / October / 3d), BTC, TODAY);
    ASSERT_TRUE(plan) << plan.error().detail;
    EXPECT_EQ(days_of(*plan), (std::vector<sys_days>{2026y / October / 1d, 2026y / October / 3d}));
    EXPECT_EQ(plan->already, 1u);
}

TEST_F(DownloadPlanTest, AFileOfOtherBarsOrAnUnfinishedOneDoesNotCount) {
    file_at(std::filesystem::path(BTC) / "BTCUSDT-LINEAR_bars_1-HOUR-LAST_20261001_00.parquet");
    file_at(std::filesystem::path(BTC) / "BTCUSDT-LINEAR_bars_1-MINUTE-LAST_20261001_00.parquet.part");
    file_at(std::filesystem::path(ETH) / "ETHUSDT-LINEAR_bars_1-MINUTE-LAST_20261001_00.parquet");

    const auto plan = plan_download(days(2026y / October / 1d, 2026y / October / 1d), BTC, TODAY);
    ASSERT_TRUE(plan) << plan.error().detail;
    EXPECT_EQ(plan->days.size(), 1u);
    EXPECT_EQ(plan->already, 0u);
}

TEST_F(DownloadPlanTest, EverythingThereLeavesNothingToFetch) {
    file_at(std::filesystem::path(BTC) / "BTCUSDT-LINEAR_bars_1-MINUTE-LAST_20261001_00.parquet");

    const auto plan = plan_download(days(2026y / October / 1d, 2026y / October / 1d), BTC, TODAY);
    ASSERT_TRUE(plan) << plan.error().detail;
    EXPECT_TRUE(plan->days.empty());
    EXPECT_EQ(plan->already, 1u);
    // Its instruments all the same, which the program checks are its venue's.
    ASSERT_EQ(plan->instruments.size(), 1u);
    EXPECT_EQ(plan->instruments[0].value(), BTC);
}

TEST_F(DownloadPlanTest, HoldsTheInstrumentsAskedForInTheirOrder) {
    auto options = days(2026y / October / 1d, 2026y / October / 1d);
    options.instruments = {std::string(ETH), std::string(BTC)};
    const auto plan = plan_download(options, "UNUSED.BYBIT", TODAY);
    ASSERT_TRUE(plan) << plan.error().detail;
    ASSERT_EQ(plan->instruments.size(), 2u);
    EXPECT_EQ(plan->instruments[0].value(), ETH);
    EXPECT_EQ(plan->instruments[1].value(), BTC);
}

TEST_F(DownloadPlanTest, RefusesWhatIsNoInstrumentId) {
    auto options = days(2026y / October / 1d, 2026y / October / 1d);
    options.instruments = {"BTCUSDT"};
    const auto plan = plan_download(options, BTC, TODAY);
    ASSERT_FALSE(plan);
    EXPECT_EQ(plan.error().errc, OptionErrc::invalid_value);
    EXPECT_EQ(plan.error().detail, "--instrument BTCUSDT: no instrument id, as BTCUSDT-LINEAR.BYBIT");
}
