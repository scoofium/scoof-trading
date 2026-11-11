// Tests for write_bars_file(): what a day's file holds, read back by Arrow as other tools would,
// and that a file under its name is always a whole one.

#include <gtest/gtest.h>

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <format>
#include <fstream>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <arrow/api.h>
#include <arrow/io/file.h>
#include <arrow/util/decimal.h>
#include <parquet/arrow/reader.h>

#include "downloader/BarsFile.h"
#include "downloader/DownloaderErrc.h"
#include "model/bar/Bar.h"
#include "model/bar/BarSpecification.h"
#include "model/bar/BarType.h"
#include "model/domain/InstrumentId.h"
#include "model/domain/Price.h"
#include "model/domain/Quantity.h"
#include "model/domain/Currency.h"
#include "model/instrument/CryptoPerpetual.h"
#include "model/instrument/Instrument.h"
#include "model/instrument/InstrumentSpec.h"
#include "store/metadata/BarTypeMetadata.h"
#include "store/metadata/FileMetadata.h"
#include "store/metadata/InstrumentMetadata.h"

namespace {
    using namespace std::chrono_literals;
    using namespace scoof;
    using downloader::DownloaderErrc;
    using downloader::write_bars_file;

    const InstrumentId BTC = *InstrumentId::from("BTCUSDT-LINEAR.BYBIT");
    const InstrumentSpec SPEC = *InstrumentSpec::from(BTC, Price<>(1, 1), Quantity<>(1, 3), Quantity<>(1, 3)); // prices at 0.1, sizes at 0.001
    const Instrument PERPETUAL{*CryptoPerpetual::from(SPEC, *Currency::from(8, "BTC"), *Currency::from(8, "USDT"), *Currency::from(8, "USDT"))};
    const BarType MINUTES(BTC, *BarSpecification::from("1-MINUTE-LAST"));

    // When the bars were fetched, long after any of them closed.
    constexpr std::chrono::milliseconds FETCHED = 1'800'000'000'000ms;

    // A bar of MINUTES at `open` tenths, closed at `closed`, as a venue's history gives it.
    Bar bar(const std::int64_t open, const std::chrono::milliseconds closed) {
        return *Bar::from(MINUTES, Price<>(open, 1), Price<>(open + 5, 1), Price<>(open - 2, 1), Price<>(open + 1, 1), Quantity<>(12345, 3), closed, FETCHED);
    }

    // The value of `result`, which the test takes for granted.
    template<typename T>
    T check(arrow::Result<T> result) {
        EXPECT_TRUE(result.ok()) << result.status().ToString();
        return std::move(result).ValueOrDie();
    }

    // The whole file at `path`, as Arrow reads it.
    std::shared_ptr<arrow::Table> table_of(const std::filesystem::path& path) {
        const auto file = check(arrow::io::ReadableFile::Open(path.string()));
        const auto reader = check(parquet::arrow::OpenFile(file, arrow::default_memory_pool()));
        return check(reader->ReadTable());
    }

    // The times in `column`, in milliseconds since the epoch.
    std::vector<std::int64_t> times_of(const arrow::Table& table, const std::string& column) {
        const auto array = std::static_pointer_cast<arrow::TimestampArray>(table.GetColumnByName(column)->chunk(0));
        std::vector<std::int64_t> out;
        for (std::int64_t row = 0; row < array->length(); ++row) {
            out.push_back(array->Value(row));
        }
        return out;
    }

    // The unscaled digits of a decimal column's value.
    std::string digits_at(const arrow::Table& table, const std::string& column, const std::int64_t row) {
        const auto array = std::static_pointer_cast<arrow::Decimal128Array>(table.GetColumnByName(column)->chunk(0));
        return arrow::Decimal128(array->GetValue(row)).ToIntegerString();
    }

    // The scale a decimal column has by the file's schema, which a file of no rows has too.
    std::int32_t scale_of(const arrow::Table& table, const std::string& column) {
        return static_cast<const arrow::Decimal128Type&>(*table.schema()->GetFieldByName(column)->type()).scale();
    }

    class BarsFileTest: public testing::Test {
    protected:
        void SetUp() override {
            root = std::filesystem::temp_directory_path() / std::format("scoof_bars_file_{}", testing::UnitTest::GetInstance()->current_test_info()->name());
            std::filesystem::remove_all(root);
            file = root / "BTCUSDT-LINEAR.BYBIT" / "BTCUSDT-LINEAR_bars_1-MINUTE-LAST_20261001_00.parquet";
            part = file;
            part += ".part";
        }

        void TearDown() override {
            std::filesystem::remove_all(root);
        }

        std::filesystem::path root;
        std::filesystem::path file;
        std::filesystem::path part;
    };
}

TEST_F(BarsFileTest, EachBarIsARowUnderTheFilesOwnName) {
    const std::vector bars{bar(670000, 60'000ms), bar(670100, 120'000ms)};
    const auto written = write_bars_file(file, MINUTES, bars, PERPETUAL);
    ASSERT_TRUE(written) << written.error().detail;

    EXPECT_TRUE(std::filesystem::exists(file));
    EXPECT_FALSE(std::filesystem::exists(part));

    const auto table = table_of(file);
    ASSERT_EQ(table->num_rows(), 2);
    EXPECT_EQ(table->num_columns(), 8);
    EXPECT_EQ(std::static_pointer_cast<arrow::StringArray>(table->GetColumnByName("bar_type")->chunk(0))->GetView(0), "BTCUSDT-LINEAR.BYBIT-1-MINUTE-LAST-EXTERNAL");
    EXPECT_EQ(digits_at(*table, "open", 0), "670000");
    EXPECT_EQ(digits_at(*table, "high", 0), "670005");
    EXPECT_EQ(digits_at(*table, "low", 0), "669998");
    EXPECT_EQ(digits_at(*table, "close", 0), "670001");
    EXPECT_EQ(digits_at(*table, "volume", 0), "12345");
    EXPECT_EQ(digits_at(*table, "open", 1), "670100");
    EXPECT_EQ(times_of(*table, "ts_venue"), (std::vector<std::int64_t>{60'000, 120'000}));
}

TEST_F(BarsFileTest, ABarKeepsWhenItClosedAndWhenItWasFetched) {
    const std::vector bars{bar(670000, 60'000ms), bar(670100, 120'000ms)};
    ASSERT_TRUE(write_bars_file(file, MINUTES, bars, PERPETUAL));
    const auto table = table_of(file);
    EXPECT_EQ(times_of(*table, "ts_venue"), (std::vector<std::int64_t>{60'000, 120'000}));
    EXPECT_EQ(times_of(*table, "ts_local"), (std::vector<std::int64_t>{FETCHED.count(), FETCHED.count()}));
}

TEST_F(BarsFileTest, ColumnsAreAtTheInstrumentsPrecisionsWhateverTheBarsHold) {
    // Whole numbers, which alone would make columns of no decimals, and a file unlike the next.
    const auto whole = *Bar::from(MINUTES, Price<>(67000, 0), Price<>(67000, 0), Price<>(67000, 0), Price<>(67000, 0), Quantity<>(12, 0), 60'000ms, FETCHED);
    const std::vector bars{whole};
    ASSERT_TRUE(write_bars_file(file, MINUTES, bars, PERPETUAL));

    const auto table = table_of(file);
    EXPECT_EQ(scale_of(*table, "open"), 1);
    EXPECT_EQ(scale_of(*table, "volume"), 3);
    EXPECT_EQ(digits_at(*table, "open", 0), "670000");
    EXPECT_EQ(digits_at(*table, "volume", 0), "12000");
}

TEST_F(BarsFileTest, ADayOfNoBarsIsAFileOfNoRows) {
    const auto written = write_bars_file(file, MINUTES, {}, PERPETUAL);
    ASSERT_TRUE(written) << written.error().detail;

    EXPECT_FALSE(std::filesystem::exists(part));
    const auto table = table_of(file);
    EXPECT_EQ(table->num_rows(), 0);
    EXPECT_EQ(table->num_columns(), 8);
    EXPECT_EQ(scale_of(*table, "close"), 1);
    EXPECT_EQ(scale_of(*table, "volume"), 3);
    // It says what it is of all the same.
    const auto instrument = store::read_instrument(file);
    ASSERT_TRUE(instrument) << instrument.error().detail;
    EXPECT_EQ(*instrument, std::optional<Instrument>(PERPETUAL));
    // And what bars it is of, which no row says.
    const auto bar_type = store::read_bar_type(file);
    ASSERT_TRUE(bar_type) << bar_type.error().detail;
    EXPECT_EQ(*bar_type, std::optional(MINUTES));
}

TEST_F(BarsFileTest, TheFileSaysWhatInstrumentItIsOf) {
    const std::vector bars{bar(670000, 60'000ms)};
    ASSERT_TRUE(write_bars_file(file, MINUTES, bars, PERPETUAL));

    // As any reader of Parquet's shows it, by its keys.
    const auto metadata = store::read_file_metadata(file);
    ASSERT_TRUE(metadata) << metadata.error().detail;
    EXPECT_EQ(store::metadata_value(*metadata, "scoof.instrument.id"), "BTCUSDT-LINEAR.BYBIT");
    EXPECT_EQ(store::metadata_value(*metadata, "scoof.instrument.kind"), "perpetual");
    EXPECT_EQ(store::metadata_value(*metadata, "scoof.instrument.price_increment"), "0.1");
    EXPECT_EQ(store::metadata_value(*metadata, "scoof.instrument.size_increment"), "0.001");
    EXPECT_EQ(store::metadata_value(*metadata, "scoof.bars.type"), "BTCUSDT-LINEAR.BYBIT-1-MINUTE-LAST-EXTERNAL");
    // And read back as the instrument it was.
    const auto instrument = store::read_instrument(file);
    ASSERT_TRUE(instrument) << instrument.error().detail;
    EXPECT_EQ(*instrument, std::optional<Instrument>(PERPETUAL));
}

TEST_F(BarsFileTest, BarsOfAnotherTypeOrInstrumentAreRefused) {
    // A bar of hours among minutes, so that the metadata would not be true of every row.
    const BarType hours(BTC, *BarSpecification::from("1-HOUR-LAST"));
    const std::vector bars{bar(670000, 60'000ms)};
    const auto mixed = write_bars_file(file, hours, bars, PERPETUAL);
    ASSERT_FALSE(mixed);
    EXPECT_EQ(mixed.error().errc, DownloaderErrc::invalid_value);
    // Bars of another instrument than the one in the metadata.
    const BarType eth(*InstrumentId::from("ETHUSDT-LINEAR.BYBIT"), *BarSpecification::from("1-MINUTE-LAST"));
    const auto other = write_bars_file(file, eth, {}, PERPETUAL);
    ASSERT_FALSE(other);
    EXPECT_EQ(other.error().errc, DownloaderErrc::invalid_value);
    EXPECT_FALSE(std::filesystem::exists(file));
    EXPECT_FALSE(std::filesystem::exists(part));
}

TEST_F(BarsFileTest, WhatARunStoppedMidwayLeftIsReplaced) {
    std::filesystem::create_directories(file.parent_path());
    std::ofstream(part) << "half of a file";

    const std::vector bars{bar(670000, 60'000ms)};
    const auto written = write_bars_file(file, MINUTES, bars, PERPETUAL);
    ASSERT_TRUE(written) << written.error().detail;

    EXPECT_FALSE(std::filesystem::exists(part));
    EXPECT_EQ(table_of(file)->num_rows(), 1);
}

TEST_F(BarsFileTest, ABarThatDoesNotFitLeavesNoFile) {
    // A price finer than the instrument's, which its column cannot hold exactly.
    const auto finer = *Bar::from(MINUTES, Price<>(6700005, 2), Price<>(6700005, 2), Price<>(6700005, 2), Price<>(6700005, 2), Quantity<>(1, 3), 60'000ms, FETCHED);
    const std::vector bars{finer};

    const auto written = write_bars_file(file, MINUTES, bars, PERPETUAL);
    ASSERT_FALSE(written);
    EXPECT_EQ(written.error().errc, DownloaderErrc::write_failed);
    EXPECT_TRUE(written.error().detail.contains(part.string())) << written.error().detail;
    EXPECT_FALSE(std::filesystem::exists(file));
    EXPECT_FALSE(std::filesystem::exists(part));
}

TEST_F(BarsFileTest, ADirectoryThatCannotBeMadeIsSaid) {
    // A file where its directory is to go.
    std::filesystem::create_directories(root);
    std::ofstream(file.parent_path()) << "in the way";

    const std::vector bars{bar(670000, 60'000ms)};
    const auto written = write_bars_file(file, MINUTES, bars, PERPETUAL);
    ASSERT_FALSE(written);
    EXPECT_EQ(written.error().errc, DownloaderErrc::write_failed);
    EXPECT_TRUE(written.error().detail.contains(file.parent_path().string())) << written.error().detail;
}

TEST_F(BarsFileTest, AFileThatCannotBeNamedLeavesNoPart) {
    // A directory, not empty, under the name the file is to have.
    std::filesystem::create_directories(file);
    std::ofstream(file / "in the way") << "kept";

    const std::vector bars{bar(670000, 60'000ms)};
    const auto written = write_bars_file(file, MINUTES, bars, PERPETUAL);
    ASSERT_FALSE(written);
    EXPECT_EQ(written.error().errc, DownloaderErrc::write_failed);
    EXPECT_FALSE(std::filesystem::exists(part));
    EXPECT_TRUE(std::filesystem::exists(file / "in the way"));
}
