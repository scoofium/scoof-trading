// Tests for a recording's layout read back: the names of the files of a period, the files of a
// recording found in its directory, and a ChainedReader reading them one after the other.

#include <gtest/gtest.h>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <vector>

#include "model/tick/TradeTick.h"
#include "store/StoreErrc.h"
#include "store/reader/TradeReader.h"
#include "store/columns/TradeColumns.h"
#include "store/reader/ChainedReader.h"
#include "store/recording/PeriodName.h"
#include "store/recording/BarHistoryLayout.h"
#include "store/recording/RecordedData.h"
#include "store/recording/RecordingFiles.h"
#include "store/recording/RecordingLayout.h"
#include "store/writer/InstrumentScales.h"
#include "store/writer/RotatingWriter.h"
#include "support/recordings.h"

namespace {
    using namespace std::chrono_literals;
    using namespace scoof;
    using store::ChainedReader;
    using store::PeriodName;
    using store::RecordedData;
    using store::test::on_7th;
    using store::test::SOL;
    using store::test::SPEC;
    using store::test::trade;
    using Minutes = std::chrono::sys_time<std::chrono::minutes>;

    // 2026-10-07 at `time` past midnight, UTC.
    Minutes at_7th(const std::chrono::minutes time) {
        return Minutes(std::chrono::sys_days{std::chrono::year(2026) / 10 / 7}) + time;
    }

    store::TradeColumns trade_columns() {
        store::TradeColumns columns;
        columns.price_precision = 3;
        columns.size_precision = 1;
        return columns;
    }

    class RecordingFilesTest: public testing::Test {
    protected:
        void TearDown() override {
            std::filesystem::remove_all(root);
        }

        // Writes trades received at `times` past midnight of the 7th, an hour's to a file.
        void record_trades(const std::vector<std::chrono::milliseconds>& times) const {
            auto writer = store::RotatingWriter<TradeTick>::create(
                {.directory = directory, .name = store::recording_name(SOL, RecordedData::Trades), .period = 1h},
                {.scales = store::instrument_scales<TradeTick>(SPEC)});
            ASSERT_TRUE(writer) << writer.error().detail;
            for (std::size_t i = 0; i < times.size(); ++i) {
                ASSERT_TRUE(writer->write(trade(142500 + static_cast<std::int64_t>(i), std::to_string(i + 1), on_7th(times[i]))));
            }
            ASSERT_TRUE(writer->close());
        }

        void touch(const std::string& name) const {
            std::filesystem::create_directories(directory);
            std::ofstream(directory / name) << "{}";
        }

        std::filesystem::path root = store::test::temp_directory("libstore_recording").parent_path();
        std::filesystem::path directory = store::recording_directory(root, SOL);
    };
}

TEST(PeriodNameTest, NamesAreReadBackAsTheyAreGiven) {
    const PeriodName hour{.begin = at_7th(10h)};
    EXPECT_EQ(store::period_file_name("SOL_trades", hour, true), "SOL_trades_20261007_10.parquet");
    EXPECT_EQ(store::parse_period_file_name("SOL_trades_20261007_10.parquet", "SOL_trades"), hour);

    const PeriodName again{.begin = at_7th(10h + 15min), .again = 2};
    EXPECT_EQ(store::period_file_name("SOL_trades", again, false), "SOL_trades_20261007_1015-2.parquet");
    EXPECT_EQ(store::parse_period_file_name("SOL_trades_20261007_1015-2.parquet", "SOL_trades"), again);
    EXPECT_EQ(store::parse_period_file_name("SOL_trades_20261007_10-1.parquet", "SOL_trades"), (PeriodName{.begin = at_7th(10h), .again = 1}));
}

TEST(PeriodNameTest, OtherNamesAreNoPeriods) {
    for (const auto* name: {"SOL_trades_20261007_10.parquet.part", "SOL_quotes_20261007_10.parquet", "SOL_trades_20261007.parquet",
                            "SOL_trades_20261307_10.parquet", "SOL_trades_20261007_24.parquet", "SOL_trades_20261007_1060.parquet",
                            "SOL_trades_20261007_10-0.parquet", "SOL_trades_20261007_10-.parquet", "SOL_trades_20261007_10x.parquet",
                            "SOL_trades_20260901_20260930.parquet", "SOL_tradesX_20261007_10.parquet"}) {
        EXPECT_FALSE(store::parse_period_file_name(name, "SOL_trades")) << name;
    }
}

TEST(RecordingLayoutTest, ADirectoryIsNamedForItsInstrument) {
    EXPECT_EQ(store::recording_directory("rec", SOL), std::filesystem::path("rec") / "SOLUSDT-LINEAR.BYBIT");
    EXPECT_EQ(store::recording_instrument("rec/SOLUSDT-LINEAR.BYBIT"), SOL);
    EXPECT_EQ(store::recording_instrument("rec/SOLUSDT-LINEAR.BYBIT/"), SOL);
    EXPECT_FALSE(store::recording_instrument("rec/SOLUSDT"));
    EXPECT_EQ(store::recording_name(SOL, RecordedData::Book), "SOLUSDT-LINEAR_orderbook");
    EXPECT_EQ(store::instruments_file_name(at_7th(15h + 7min), 2), "instruments_20261007_1507_2.json");
}

TEST(RecordingLayoutTest, TheNamesOfSavedInstrumentsAreReadBack) {
    using store::InstrumentsPage;
    EXPECT_EQ(store::parse_instruments_file_name("instruments_20261007_1507_2.json"), (InstrumentsPage{.saved = at_7th(15h + 7min), .page = 2}));
    EXPECT_EQ(store::parse_instruments_file_name("instruments_3.json"), (InstrumentsPage{.page = 3})); // undated, of before
    for (const auto* name: {"instruments.json", "instruments_0.json", "instruments_20261007_1507_0.json", "instruments_20261007_1507.json",
                            "instruments_20261307_1507_1.json", "instruments_20261007_2407_1.json", "instruments_2026107_1507_1.json",
                            "instruments_20261007_1507_1_1.json", "instruments_x.json", "instruments_1.json.part"}) {
        EXPECT_FALSE(store::parse_instruments_file_name(name)) << name;
    }
}

TEST_F(RecordingFilesTest, EachKindsFilesAreFoundInTheOrderOfTheirPeriods) {
    record_trades({11h, 12h});
    record_trades({9h, 11h + 30min}); // a second run's: of the 11 o'clock period, "-1"
    touch("SOLUSDT-LINEAR_funding_20261007_00.parquet");
    touch("SOLUSDT-LINEAR_orderbook_20261007_12.parquet.part");
    touch("instruments_2.json");
    touch("instruments_1.json");
    touch("notes.txt");
    touch("SOLUSDT_trades_20261007_10.parquet"); // another symbol's

    const auto files = store::find_recording(directory, SOL);
    ASSERT_TRUE(files) << files.error().detail;
    EXPECT_EQ(files->trades, (std::vector{directory / "SOLUSDT-LINEAR_trades_20261007_09.parquet", directory / "SOLUSDT-LINEAR_trades_20261007_11.parquet",
                                          directory / "SOLUSDT-LINEAR_trades_20261007_11-1.parquet", directory / "SOLUSDT-LINEAR_trades_20261007_12.parquet"}));
    EXPECT_EQ(files->funding, std::vector{directory / "SOLUSDT-LINEAR_funding_20261007_00.parquet"});
    EXPECT_TRUE(files->books.empty());
    EXPECT_TRUE(files->quotes.empty());
    EXPECT_EQ(files->incomplete, std::vector{directory / "SOLUSDT-LINEAR_orderbook_20261007_12.parquet.part"});
    EXPECT_EQ(files->instruments, (std::vector{directory / "instruments_1.json", directory / "instruments_2.json"}));
    EXPECT_EQ(&files->of(RecordedData::Funding), &files->funding);
    EXPECT_FALSE(files->empty());
}

TEST_F(RecordingFilesTest, TheReplayStartsUnderTheListOfItsFirstPeriod) {
    record_trades({9h, 10h, 11h}); // its periods start at 9, 10 and 11
    const auto list = [&](const std::chrono::minutes saved, const std::size_t pages) {
        for (std::size_t page = 1; page <= pages; ++page) {
            touch(store::instruments_file_name(at_7th(saved), page));
        }
    };
    list(-2h, 1);         // a run of the day before
    list(9h + 7min, 2);   // the run that began recording at 9
    list(10h + 30min, 1); // a run begun later
    touch("instruments_1.json"); // undated, passed over once lists are dated

    // From the start: the 9:07 list, saved before 10, when the first period ended.
    const auto all = store::find_recording(directory, SOL);
    ASSERT_TRUE(all);
    EXPECT_EQ(all->instruments, (std::vector{directory / "instruments_20261007_0907_1.json", directory / "instruments_20261007_0907_2.json"}));
    EXPECT_EQ(all->instruments_saved, at_7th(9h + 7min));

    // From 10: its first period ends at 11, so the 10:30 list, saved before then.
    const auto from_ten = store::find_recording(directory, SOL, {.from = at_7th(10h)});
    ASSERT_TRUE(from_ten);
    EXPECT_EQ(from_ten->instruments_saved, at_7th(10h + 30min));

    // From 11, the one period alone, its hour: the 10:30 list still, the newest before 12.
    const auto from_eleven = store::find_recording(directory, SOL, {.from = at_7th(11h)});
    ASSERT_TRUE(from_eleven);
    EXPECT_EQ(from_eleven->instruments_saved, at_7th(10h + 30min));
    EXPECT_EQ(from_eleven->instruments.size(), 1u);
}

TEST_F(RecordingFilesTest, ARecordingOlderThanItsListsTakesTheOldest) {
    record_trades({9h});
    touch(store::instruments_file_name(at_7th(14h), 1));
    touch(store::instruments_file_name(at_7th(12h), 1));
    const auto files = store::find_recording(directory, SOL);
    ASSERT_TRUE(files);
    EXPECT_EQ(files->instruments_saved, at_7th(12h));

    // Undated alone, it is taken, saved at no known time.
    std::filesystem::remove(directory / store::instruments_file_name(at_7th(14h), 1));
    std::filesystem::remove(directory / store::instruments_file_name(at_7th(12h), 1));
    touch("instruments_1.json");
    const auto undated = store::find_recording(directory, SOL);
    ASSERT_TRUE(undated);
    EXPECT_EQ(undated->instruments, std::vector{directory / "instruments_1.json"});
    EXPECT_FALSE(undated->instruments_saved);
}

TEST_F(RecordingFilesTest, ARangeTakesThePeriodsThatStartInIt) {
    record_trades({9h, 10h, 11h});
    const auto from = store::find_recording(directory, SOL, {.from = at_7th(10h)});
    ASSERT_TRUE(from);
    EXPECT_EQ(from->trades.size(), 2u);
    const auto until = store::find_recording(directory, SOL, {.from = at_7th(10h), .until = at_7th(11h)});
    ASSERT_TRUE(until);
    EXPECT_EQ(until->trades, std::vector{directory / "SOLUSDT-LINEAR_trades_20261007_10.parquet"});
    const auto none = store::find_recording(directory, SOL, {.from = at_7th(24h)});
    ASSERT_TRUE(none);
    EXPECT_TRUE(none->empty());
}

TEST_F(RecordingFilesTest, ADirectoryThatIsNoneIsSaid) {
    const auto files = store::find_recording(directory, SOL);
    ASSERT_FALSE(files);
    EXPECT_EQ(files.error().errc, store::StoreErrc::open_failed);
}

TEST_F(RecordingFilesTest, AChainedReaderReadsTheFilesAsOne) {
    record_trades({9h, 9h + 1min, 10h, 11h + 30min});
    const auto files = store::find_recording(directory, SOL);
    ASSERT_TRUE(files);
    auto reader = ChainedReader<store::TradeReader, store::TradeColumns>::open(files->trades, trade_columns());
    ASSERT_TRUE(reader) << reader.error().detail;
    EXPECT_EQ(reader->files(), 3u);
    std::vector<std::string> ids;
    while (auto next = reader->next()) {
        ids.emplace_back(next->trade_id());
    }
    EXPECT_FALSE(reader->error());
    EXPECT_EQ(ids, (std::vector<std::string>{"1", "2", "3", "4"}));
    EXPECT_EQ(reader->count(), 4u);
    EXPECT_EQ(reader->path(), files->trades.back());
    EXPECT_FALSE(reader->next()); // and stays done
}

TEST_F(RecordingFilesTest, AChainedReaderStopsAtAFileItCannotRead) {
    record_trades({9h, 10h});
    touch("SOLUSDT-LINEAR_trades_20261007_11.parquet"); // no Parquet file
    const auto files = store::find_recording(directory, SOL);
    ASSERT_TRUE(files);
    ASSERT_EQ(files->trades.size(), 3u);
    auto reader = ChainedReader<store::TradeReader, store::TradeColumns>::open(files->trades, trade_columns());
    ASSERT_TRUE(reader);
    EXPECT_TRUE(reader->next());
    EXPECT_TRUE(reader->next());
    EXPECT_FALSE(reader->next());
    ASSERT_TRUE(reader->error());
    EXPECT_EQ(reader->error()->errc, store::StoreErrc::open_failed);
    EXPECT_TRUE(reader->error()->detail.starts_with((directory / "SOLUSDT-LINEAR_trades_20261007_11.parquet").string() + ": ")) << reader->error()->detail;
    EXPECT_EQ(reader->path(), files->trades.back());
    EXPECT_EQ(reader->count(), 2u);

    // The first is opened at once, and none at all is nothing to read.
    EXPECT_FALSE((ChainedReader<store::TradeReader, store::TradeColumns>::open({directory / "SOLUSDT-LINEAR_trades_20261007_11.parquet"}, trade_columns())));
    EXPECT_FALSE((ChainedReader<store::TradeReader, store::TradeColumns>::open({}, trade_columns())));
}

TEST(BarHistoryLayoutTest, EachDayOfEachBarsHasAFileBesideTheRecording) {
    const auto bars = *BarSpecification::from("1-MINUTE-LAST");
    const std::chrono::sys_days day{std::chrono::year(2026) / 10 / 7};

    EXPECT_EQ(store::bar_history_name(SOL, bars), "SOLUSDT-LINEAR_bars_1-MINUTE-LAST");
    const auto file = store::bar_history_file("rec", SOL, bars, day);
    EXPECT_EQ(file, std::filesystem::path("rec") / "SOLUSDT-LINEAR.BYBIT" / "SOLUSDT-LINEAR_bars_1-MINUTE-LAST_20261007_00.parquet");
    EXPECT_EQ(file.parent_path(), store::recording_directory("rec", SOL));

    // Its day is read back as a recording's period is, and it is taken for no other bars' file.
    const auto period = store::parse_period_file_name(file.filename().string(), store::bar_history_name(SOL, bars));
    EXPECT_EQ(period, (PeriodName{.begin = at_7th(0min)}));
    EXPECT_FALSE(store::parse_period_file_name(file.filename().string(), store::bar_history_name(SOL, *BarSpecification::from("1-HOUR-LAST"))));
}
