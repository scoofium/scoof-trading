#pragma once

// Days of bars as the downloader writes them, under a directory of the test's own.

#include <gtest/gtest.h>

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <format>
#include <random>
#include <string_view>
#include <vector>

#include "model/bar/Bar.h"
#include "model/bar/BarType.h"
#include "model/domain/Price.h"
#include "model/domain/Quantity.h"
#include "store/recording/BarHistoryLayout.h"
#include "store/writer/ParquetWriter.h"
#include "tools/str/CString.h"

namespace scoof::visualizer::test {
    inline const BarType BTC_MINUTES = *BarType::from("BTCUSDT-LINEAR.BYBIT-1-MINUTE-LAST-EXTERNAL");
    inline constexpr std::chrono::sys_days NOVEMBER_1{std::chrono::year(2026) / 11 / 1};

    // A directory of its own in the temporary one, removed with it.
    class TempData final {
    public:
        TempData():
            _root(std::filesystem::temp_directory_path() / std::format("visualizer_test_{:08x}", std::random_device{}())) {
            std::filesystem::create_directories(_root);
        }

        TempData(const TempData&) = delete;
        TempData& operator=(const TempData&) = delete;

        ~TempData() {
            std::error_code ignored;
            static_cast<void>(std::filesystem::remove_all(_root, ignored));
        }

        [[nodiscard]]
        const std::filesystem::path& root() const noexcept {
            return _root;
        }

    private:
        std::filesystem::path _root;
    };

    // The minute bar of BTC that opens `minute` minutes into `day`, of a price of 67000 + its
    // minute of the day, at 0.1, and a volume of 1.5 + its minute of the day, at 0.001.
    inline Bar minute_bar(const std::chrono::sys_days day, const int minute) {
        const auto opens = std::chrono::milliseconds(day.time_since_epoch()) + std::chrono::minutes(minute);
        const std::int64_t price = 670000 + 10 * (minute % 1440);
        const auto closes = opens + std::chrono::minutes(1);
        return *Bar::from(BTC_MINUTES, Price<>(price, 1), Price<>(price + 5, 1), Price<>(price - 5, 1), Price<>(price + 2, 1),
                          Quantity<>(static_cast<std::uint64_t>(1500 + 1000 * (minute % 1440)), 3), closes, closes + std::chrono::seconds(30));
    }

    // Writes `bars` to `file` as the downloader does, at the instrument's scales.
    inline void write_bars(const std::filesystem::path& file, const std::vector<Bar>& bars) {
        std::filesystem::create_directories(file.parent_path());
        store::ParquetWriterOptions options;
        for (const std::string_view price: {"open", "high", "low", "close"}) {
            static_cast<void>(options.scales.try_emplace(CString<>(price), FixedPrecision{1}));
        }
        static_cast<void>(options.scales.try_emplace(CString<>("volume"), FixedPrecision{3}));
        auto writer = store::ParquetWriter<Bar>::create(file, std::move(options));
        ASSERT_TRUE(writer) << writer.error().detail;
        for (const Bar& bar: bars) {
            const auto written = writer->write(bar);
            ASSERT_TRUE(written) << written.error().detail;
        }
        const auto closed = writer->close();
        ASSERT_TRUE(closed) << closed.error().detail;
    }

    // The day `day` days after November 1st, all `minutes` of its first minutes, in its file under `root`.
    inline void write_day(const std::filesystem::path& root, const int day, const int minutes) {
        const auto date = NOVEMBER_1 + std::chrono::days(day);
        std::vector<Bar> bars;
        for (int minute = 0; minute < minutes; ++minute) {
            bars.push_back(minute_bar(date, minute));
        }
        write_bars(store::bar_history_file(root, BTC_MINUTES.instrument_id(), BTC_MINUTES.spec(), date), bars);
    }
}
