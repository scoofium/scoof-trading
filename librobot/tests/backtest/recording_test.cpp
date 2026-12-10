// Tests for run_backtest() over a recording given by its directory (--data): its files found and
// read as one, period after period, and its instrument as the venue listed it when recorded.

#include <gtest/gtest.h>

#include <array>
#include <chrono>
#include <expected>
#include <filesystem>
#include <format>
#include <fstream>
#include <random>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "model/domain/InstrumentId.h"
#include "model/domain/Price.h"
#include "model/domain/Quantity.h"
#include "model/instrument/InstrumentSpec.h"
#include "model/liquidation/Liquidation.h"
#include "model/tick/QuoteTick.h"
#include "model/tick/TradeTick.h"
#include "output/report/RecordingReporter.h"
#include "output/report/ReportLevel.h"
#include "robot/backtest/BacktestInputs.h"
#include "robot/backtest/BacktestOptions.h"
#include "robot/backtest/BacktestRunner.h"
#include "robot/backtest/BacktestVenue.h"
#include "robot/backtest/InstrumentsErrc.h"
#include "robot/backtest/InstrumentsError.h"
#include "robot/strategy/StrategyRegistry.h"
#include "store/recording/RecordedData.h"
#include "store/recording/RecordingLayout.h"
#include "store/writer/InstrumentScales.h"
#include "store/writer/RotatingWriter.h"
#include "support/test_strategies.h"

namespace {
    using namespace std::chrono_literals;
    using namespace scoof;
    using robot::BacktestOptions;
    using scoof::output::RecordingReporter;
    using scoof::output::ReportLevel;
    using robot::test::PERP;

    const InstrumentId& perp() {
        static const InstrumentId id = *InstrumentId::from(PERP);
        return id;
    }

    const InstrumentSpec& perp_spec() {
        static const InstrumentSpec spec = spec_of(*robot::test::perp_alone().find(perp()));
        return spec;
    }

    // 2026-10-07 at `time` past midnight, UTC.
    std::chrono::milliseconds on_7th(const std::chrono::milliseconds time) {
        return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::sys_days{std::chrono::year(2026) / 10 / 7}.time_since_epoch()) + time;
    }

    const robot::StrategyRegistry& registry() {
        static const robot::StrategyRegistry made = robot::test::two_strategies();
        return made;
    }

    // A venue whose saved list is the word "perp", which lists PERP.
    [[nodiscard]]
    std::expected<void, robot::InstrumentsError> read_perp(const InstrumentId&, const std::span<const std::string_view> responses, Instruments& instruments) {
        if (responses.size() != 1 || responses[0] != "perp") {
            return std::unexpected(robot::InstrumentsError{robot::InstrumentsErrc::invalid_response, "not a list"});
        }
        instruments = robot::test::perp_alone();
        return {};
    }

    const std::array VENUES{robot::BacktestVenue{.venue = "BINANCE", .read = read_perp}};

    class BacktestRecordingTest: public testing::Test {
    protected:
        void TearDown() override {
            std::filesystem::remove_all(root);
        }

        // Writes `items` to the recording, an hour's to a file, as the collector does.
        template<typename T>
        void record(const store::RecordedData data, const std::vector<T>& items) const {
            auto writer = store::RotatingWriter<T>::create({.directory = directory, .name = store::recording_name(perp(), data), .period = 1h},
                                                           {.scales = store::instrument_scales<T>(perp_spec())});
            ASSERT_TRUE(writer) << writer.error().detail;
            for (const T& item: items) {
                ASSERT_TRUE(writer->write(item));
            }
            ASSERT_TRUE(writer->close());
        }

        // Five trades, at 100.00 and up a cent each, the first two at 9 o'clock, the rest at 10.
        void record_trades() const {
            std::vector<TradeTick> trades;
            for (int i = 0; i < 5; ++i) {
                const auto at = on_7th((i < 2 ? 9h : 10h) + std::chrono::seconds(i));
                trades.push_back(*TradeTick::from(perp(), Price(10000 + i, 2), Quantity(1000, 3), AggressorSide::Buyer, std::to_string(i), at, at));
            }
            record(store::RecordedData::Trades, trades);
        }

        // Saves `list` as a run of the collector would have at `saved` past midnight of the 7th.
        void save_instruments(const std::string_view list, const std::chrono::minutes saved = 9h) const {
            std::filesystem::create_directories(directory);
            const auto at = std::chrono::floor<std::chrono::minutes>(std::chrono::sys_time<std::chrono::milliseconds>(on_7th(saved)));
            std::ofstream(directory / store::instruments_file_name(at, 1)) << list;
        }

        int run(BacktestOptions options, RecordingReporter& to) const {
            if (!options.data) {
                options.data = directory.string();
            }
            return robot::run_backtest(options, robot::BacktestInputs{.venues = VENUES}, to, registry());
        }

        int run(BacktestOptions options) {
            return run(std::move(options), said);
        }

        std::filesystem::path root = std::filesystem::temp_directory_path() / std::format("robot_recording_{:08x}", std::random_device{}());
        std::filesystem::path directory = store::recording_directory(root, perp());
        RecordingReporter said;
    };
}

TEST_F(BacktestRecordingTest, ARecordingsFilesAreReplayedAsOneWithItsSavedInstrument) {
    record_trades();
    save_instruments("perp");
    ASSERT_EQ(run({}), 0) << (said.lines(ReportLevel::error).empty() ? "" : said.lines(ReportLevel::error).front());

    EXPECT_TRUE(said.said(ReportLevel::info, ": 2 files of trades, 0 of order books, 0 of quotes, 0 of funding rates, 0 of liquidations")) << said.lines().front();
    EXPECT_TRUE(said.said(ReportLevel::info, "SOLUSDT-PERP.BINANCE: prices at 0.01, sizes at 0.001, at least 0.001, settled in USDT; as its venue listed it on 2026-10-07 09:00"));
    EXPECT_TRUE(said.said(ReportLevel::info, "backtest of SOLUSDT-PERP.BINANCE: 5 items replayed, 2026-10-07 09:00:00 to 2026-10-07 10:00:04"));
    EXPECT_TRUE(said.said(ReportLevel::info, "orders: 1 submitted, 1 fills"));
    EXPECT_TRUE(said.said(ReportLevel::info, "no order books or quotes"));
}

TEST_F(BacktestRecordingTest, ItsInstrumentIsAsListedWhenItsFirstDayWasRecorded) {
    record_trades();
    save_instruments("perp", 9h);
    save_instruments("not a list", 30h); // a later run's, of the next day: not read
    ASSERT_EQ(run({}), 0) << (said.lines(ReportLevel::error).empty() ? "" : said.lines(ReportLevel::error).front());
    EXPECT_TRUE(said.said(ReportLevel::info, "as its venue listed it on 2026-10-07 09:00"));
}

TEST_F(BacktestRecordingTest, ItsQuotesAreFilledAgainstWhenThereAreNoBooks) {
    record_trades();
    const auto at = on_7th(9h);
    record(store::RecordedData::Quotes, std::vector{QuoteTick::from(perp(), scoof::Price(9990, 2), scoof::Price(10010, 2), scoof::Quantity(5000, 3), scoof::Quantity(5000, 3), at - 1s, at - 1s).value()});
    ASSERT_EQ(run({}), 0);
    EXPECT_TRUE(said.said(ReportLevel::info, ": 2 files of trades, 0 of order books, 1 of quotes"));
    EXPECT_TRUE(said.said(ReportLevel::info, "made of the options")); // none saved
    EXPECT_TRUE(said.said(ReportLevel::info, "6 items replayed"));
    EXPECT_FALSE(said.said(ReportLevel::info, "no order books or quotes"));
}

TEST_F(BacktestRecordingTest, ItsLiquidationsAreGivenToTheStrategy) {
    record_trades();
    const auto at = on_7th(9h + 500ms);
    record(store::RecordedData::Liquidations, std::vector{*Liquidation::from(perp(), PositionSide::Long, Price(9950, 2), Quantity(2000, 3), at, at)});
    ASSERT_EQ(run({}), 0) << (said.lines(ReportLevel::error).empty() ? "" : said.lines(ReportLevel::error).front());
    EXPECT_TRUE(said.said(ReportLevel::info, ": 2 files of trades, 0 of order books, 0 of quotes, 0 of funding rates, 1 of liquidations"));
    EXPECT_TRUE(said.said(ReportLevel::info, "hold: a long of 2.000 liquidated at 99.50"));
    EXPECT_TRUE(said.said(ReportLevel::info, "6 items replayed"));
    EXPECT_TRUE(said.said(ReportLevel::info, "1 liquidations")) << "its file's count";
}

TEST_F(BacktestRecordingTest, ItsDaysAreChosen) {
    record_trades();
    using namespace std::chrono;
    ASSERT_EQ(run({.from = sys_days(2026y / October / 7), .to = sys_days(2026y / October / 7)}), 0);
    EXPECT_TRUE(said.said(ReportLevel::info, "2 files of trades, 0 of order books, 0 of quotes, 0 of funding rates, 0 of liquidations from 2026-10-07 to 2026-10-07"));

    RecordingReporter later;
    EXPECT_EQ(run({.from = sys_days(2026y / October / 8)}, later), 2);
    EXPECT_TRUE(later.said(ReportLevel::error, std::format("error: {} has no recording of SOLUSDT-PERP.BINANCE from 2026-10-08 to its end", directory.string())));
}

TEST_F(BacktestRecordingTest, WhatCannotBeReplayedIsSaid) {
    // No directory, or one named for no instrument.
    EXPECT_EQ(run({}), 2);
    EXPECT_TRUE(said.said(ReportLevel::error, "error: " + directory.string() + ": "));
    EXPECT_EQ(run({.data = (root / "SOLUSDT").string()}), 2);
    EXPECT_TRUE(said.said(ReportLevel::error, "is no recording: its directory is named for its instrument's id"));

    record_trades();
    save_instruments("perp");
    // A strategy of another instrument than the recording's.
    BacktestOptions other;
    other.strategy.strategy = "buyandhold";
    other.strategy.params.set("instrument", "BTCUSDT-PERP.BINANCE");
    EXPECT_EQ(run(other), 2);
    EXPECT_TRUE(said.said(ReportLevel::error, "is a recording of SOLUSDT-PERP.BINANCE, and the strategy buyandhold trades BTCUSDT-PERP.BINANCE"));

    // An instrument made of the options, when the recording has the venue's own.
    EXPECT_EQ(run({.makes_instrument = "--price-precision"}), 2);
    EXPECT_TRUE(said.said(ReportLevel::error, "error: --price-precision makes an instrument, but the recording has the venue's own saved"));
}

TEST_F(BacktestRecordingTest, AFileThatCannotBeReadEndsItsKindsReplay) {
    record_trades();
    std::ofstream(directory / std::format("{}_20261007_11.parquet", store::recording_name(perp(), store::RecordedData::Trades))) << "no parquet";
    EXPECT_EQ(run({}), 1);
    EXPECT_TRUE(said.said(ReportLevel::info, "5 items replayed"));
    EXPECT_TRUE(said.said(ReportLevel::error, "(3 files) stopped after 5 trades: " + (directory / "SOLUSDT-PERP_trades_20261007_11.parquet").string() + ": "))
        << said.lines(ReportLevel::error).back();
}

TEST_F(BacktestRecordingTest, ADepositItsCurrencyCannotHoldIsRefused) {
    record_trades();
    save_instruments("perp");
    // 10^11 USDT is past what a balance of hundred-millionths can count: the account would start
    // with nothing.
    EXPECT_EQ(run({.deposit = "100000000000"}), 2);
    EXPECT_TRUE(said.said(ReportLevel::error, "error: 100000000000 is no amount to deposit")) << (said.lines(ReportLevel::error).empty() ? "" : said.lines(ReportLevel::error).front());
    EXPECT_FALSE(said.said(ReportLevel::info, "items replayed"));
}
