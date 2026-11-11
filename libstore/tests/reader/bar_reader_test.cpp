#include <gtest/gtest.h>

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <format>
#include <functional>
#include <optional>
#include <random>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "model/bar/Bar.h"
#include "model/bar/BarType.h"
#include "model/domain/Price.h"
#include "model/domain/Quantity.h"
#include "store/reader/BarReader.h"
#include "store/reader/ChainedReader.h"
#include "store/recording/BarHistoryFiles.h"
#include "store/recording/BarHistoryLayout.h"
#include "model/domain/Currency.h"
#include "model/domain/InstrumentId.h"
#include "model/instrument/CryptoPerpetual.h"
#include "model/instrument/Instrument.h"
#include "model/instrument/InstrumentSpec.h"
#include "store/metadata/BarTypeMetadata.h"
#include "store/writer/BarOptions.h"
#include "store/writer/ParquetWriter.h"
#include "support/parquet_files.h"
#include "tools/str/CString.h"

namespace {
    using namespace std::chrono_literals;
    using namespace scoof;
    using store::BarColumns;
    using store::BarReader;
    using store::StoreErrc;
    using store::StoreError;
    using store::test::decimals;
    using store::test::int64s;
    using store::test::strings;
    using store::test::temp_path;
    using store::test::timestamps;
    using store::test::write_parquet;

    const BarType BTC_MINUTES = *BarType::from("BTCUSDT-LINEAR.BYBIT-1-MINUTE-LAST-EXTERNAL");

    // A minute bar of BTC closing at `minute`, prices at 0.1, volume at 0.001, as Bybit's.
    Bar minute_bar(const std::int64_t open, const std::int64_t high, const std::int64_t low, const std::int64_t close, const std::uint64_t volume, const int minute) {
        const auto closed = std::chrono::milliseconds(std::chrono::minutes(minute));
        return *Bar::from(BTC_MINUTES, Price<>(open, 1), Price<>(high, 1), Price<>(low, 1), Price<>(close, 1), Quantity<>(volume, 3), closed, closed + 250ms);
    }

    // The scales the downloader writes a bar's columns at, of an instrument of prices at 0.1
    // and sizes at 0.001.
    store::ParquetWriterOptions instrument_scales() {
        store::ParquetWriterOptions options;
        for (const std::string_view price: {"open", "high", "low", "close"}) {
            static_cast<void>(options.scales.try_emplace(CString<>(price), FixedPrecision{1}));
        }
        static_cast<void>(options.scales.try_emplace(CString<>("volume"), FixedPrecision{3}));
        return options;
    }

    void write_bars(const std::filesystem::path& path, const std::vector<Bar>& bars, store::ParquetWriterOptions options) {
        auto writer = store::ParquetWriter<Bar>::create(path, std::move(options));
        ASSERT_TRUE(writer) << writer.error().detail;
        for (const Bar& bar: bars) {
            const auto written = writer->write(bar);
            ASSERT_TRUE(written) << written.error().detail;
        }
        const auto closed = writer->close();
        ASSERT_TRUE(closed) << closed.error().detail;
    }

    // Every bar `reader` gives, and how it ended.
    template<typename Reader>
    std::pair<std::vector<Bar>, std::optional<StoreError>> read_all(Reader& reader) {
        std::vector<Bar> bars;
        while (auto bar = reader.next()) {
            bars.push_back(*bar);
        }
        EXPECT_EQ(reader.count(), bars.size());
        return {bars, reader.error()};
    }

    void expect_same(const Bar& read, const Bar& written) {
        EXPECT_EQ(&read.bar_type(), &BTC_MINUTES);
        EXPECT_EQ(read.open(), written.open());
        EXPECT_EQ(read.high(), written.high());
        EXPECT_EQ(read.low(), written.low());
        EXPECT_EQ(read.close(), written.close());
        EXPECT_EQ(read.volume(), written.volume());
        EXPECT_EQ(read.open().precision(), written.open().precision());
        EXPECT_EQ(read.volume().precision(), written.volume().precision());
        EXPECT_EQ(read.ts_venue(), written.ts_venue());
        EXPECT_EQ(read.ts_local(), written.ts_local());
    }

    class BarReaderTest: public testing::Test {
    protected:
        void TearDown() override {
            std::filesystem::remove(path);
        }

        std::pair<std::vector<Bar>, std::optional<StoreError>> read(const BarColumns& columns = {}) {
            auto reader = BarReader::open(path, columns, BTC_MINUTES);
            EXPECT_TRUE(reader) << reader.error().detail;
            if (!reader) {
                return {{}, reader.error()};
            }
            return read_all(*reader);
        }

        std::filesystem::path path = temp_path("libstore_bar_reader");
    };
}

TEST_F(BarReaderTest, BarsTheDownloaderWritesAreReadBackAsTheyWere) {
    const std::vector written{minute_bar(670000, 670500, 669800, 670100, 12345, 1), minute_bar(670100, 670100, 669000, 669000, 0, 2)};
    write_bars(path, written, instrument_scales());

    auto reader = BarReader::open(path, {}, BTC_MINUTES);
    ASSERT_TRUE(reader) << reader.error().detail;
    // The precisions are the columns' scales, as none are given.
    EXPECT_EQ(reader->price_precision(), 1);
    EXPECT_EQ(reader->size_precision(), 3);
    const auto [bars, error] = read_all(*reader);

    EXPECT_FALSE(error) << error->detail;
    ASSERT_EQ(bars.size(), 2u);
    expect_same(bars[0], written[0]);
    expect_same(bars[1], written[1]);
}

TEST_F(BarReaderTest, PricesAtScalesOfTheirOwnAreReadAtTheFinest) {
    // ParquetWriter writes a bar's prices at one scale; another writer need not.
    write_parquet(path, {
        {"bar_type", strings({BTC_MINUTES.to_string()})},
        {"open", decimals(18, 0, {"67000"})},
        {"high", decimals(18, 1, {"67000.5"})},
        {"low", decimals(18, 2, {"66999.25"})},
        {"close", decimals(18, 0, {"67000"})},
        {"volume", decimals(18, 0, {"2"})},
        {"ts_venue", timestamps(arrow::TimeUnit::MILLI, {60'000})},
        {"ts_local", timestamps(arrow::TimeUnit::MILLI, {60'250})},
    });

    const auto [bars, error] = read();

    EXPECT_FALSE(error) << error->detail;
    ASSERT_EQ(bars.size(), 1u);
    EXPECT_EQ(bars[0].open(), Price<>(6700000, 2));
    EXPECT_EQ(bars[0].open().precision(), 2);
    EXPECT_EQ(bars[0].high(), Price<>(6700050, 2));
    EXPECT_EQ(bars[0].low(), Price<>(6699925, 2));
    EXPECT_EQ(bars[0].volume(), Quantity<>(2, 0));
    EXPECT_EQ(bars[0].ts_local(), 60'250ms);
}

TEST_F(BarReaderTest, AFileOfAnotherLayoutNamesItsColumnsAndPrecisions) {
    // Text prices, times in milliseconds, and no bar type: every row is the reader's.
    write_parquet(path, {
        {"close_time", int64s({60'000, 120'000})},
        {"o", strings({"67000.0", "67010"})},
        {"h", strings({"67050.5", "67010"})},
        {"l", strings({"66980", "66900.1"})},
        {"c", strings({"67010.0", "66900.1"})},
        {"v", strings({"12.345", "0"})},
    });
    BarColumns columns;
    columns.bar_type.reset();
    columns.time.ts_venue = "close_time";
    columns.time.ts_local.reset();
    columns.open = "o";
    columns.high = "h";
    columns.low = "l";
    columns.close = "c";
    columns.volume = "v";
    columns.price_precision = 1;
    columns.size_precision = 3;

    const auto [bars, error] = read(columns);

    EXPECT_FALSE(error) << error->detail;
    ASSERT_EQ(bars.size(), 2u);
    EXPECT_EQ(bars[0].high(), Price<>(670505, 1));
    EXPECT_EQ(bars[0].volume(), Quantity<>(12345, 3));
    EXPECT_EQ(bars[1].low(), Price<>(669001, 1));
    // With no ts_local, it is ts_venue.
    EXPECT_EQ(bars[1].ts_venue(), 120'000ms);
    EXPECT_EQ(bars[1].ts_local(), 120'000ms);
}

TEST_F(BarReaderTest, APrecisionNotGivenIsRefusedOfAColumnOfNoScale) {
    write_parquet(path, {
        {"bar_type", strings({BTC_MINUTES.to_string()})},
        {"open", strings({"67000.0"})},
        {"high", decimals(18, 1, {"67000.0"})},
        {"low", decimals(18, 1, {"67000.0"})},
        {"close", decimals(18, 1, {"67000.0"})},
        {"volume", decimals(18, 3, {"1.000"})},
        {"ts_venue", timestamps(arrow::TimeUnit::MILLI, {60'000})},
        {"ts_local", timestamps(arrow::TimeUnit::MILLI, {60'000})},
    });

    const auto refused = BarReader::open(path, {}, BTC_MINUTES);
    ASSERT_FALSE(refused);
    EXPECT_EQ(refused.error().errc, StoreErrc::unsupported_column_type);
    EXPECT_NE(refused.error().detail.find("'open'"), std::string::npos) << refused.error().detail;

    // Given, it is read at it.
    BarColumns columns;
    columns.price_precision = 1;
    const auto [bars, error] = read(columns);
    EXPECT_FALSE(error) << error->detail;
    ASSERT_EQ(bars.size(), 1u);
    EXPECT_EQ(bars[0].open(), Price<>(670000, 1));
}

TEST_F(BarReaderTest, BarsOfAnotherTypeStopTheReader) {
    write_bars(path, {minute_bar(670000, 670500, 669800, 670100, 12345, 1)}, instrument_scales());
    const BarType hours = *BarType::from("BTCUSDT-LINEAR.BYBIT-1-HOUR-LAST-EXTERNAL");

    auto reader = BarReader::open(path, {}, hours);
    ASSERT_TRUE(reader) << reader.error().detail;
    EXPECT_FALSE(reader->next());
    ASSERT_TRUE(reader->error());
    EXPECT_EQ(reader->error()->errc, StoreErrc::invalid_value);
    EXPECT_NE(reader->error()->detail.find("bar_type"), std::string::npos) << reader->error()->detail;
    EXPECT_FALSE(reader->next()); // and stays stopped
}

TEST_F(BarReaderTest, AFileThatSaysItHoldsBarsOfAnotherTypeIsRefusedAtOnce) {
    const auto spec = InstrumentSpec::from(BTC_MINUTES.instrument_id(), Price<>(1, 1), Quantity<>(1, 3), Quantity<>(1, 3));
    const Instrument perpetual{*CryptoPerpetual::from(*spec, *Currency::from(8, "BTC"), *Currency::from(8, "USDT"), *Currency::from(8, "USDT"))};
    // Of no rows, which the rows' column cannot say anything of.
    write_bars(path, {}, store::bar_options(perpetual, BTC_MINUTES));
    const auto written = store::read_bar_type(path);
    ASSERT_TRUE(written) << written.error().detail;
    EXPECT_EQ(*written, std::optional(BTC_MINUTES));

    const auto mine = BarReader::open(path, {}, BTC_MINUTES);
    ASSERT_TRUE(mine) << mine.error().detail;
    const auto other = BarReader::open(path, {}, *BarType::from("BTCUSDT-LINEAR.BYBIT-1-HOUR-LAST-EXTERNAL"));
    ASSERT_FALSE(other);
    EXPECT_EQ(other.error().errc, StoreErrc::invalid_value);
    EXPECT_NE(other.error().detail.find("scoof.bars.type"), std::string::npos) << other.error().detail;
}

TEST_F(BarReaderTest, AHighThatDoesNotBoundTheCloseStopsTheReader) {
    write_parquet(path, {
        {"bar_type", strings({BTC_MINUTES.to_string()})},
        {"open", decimals(18, 1, {"67000.0"})},
        {"high", decimals(18, 1, {"67000.0"})},
        {"low", decimals(18, 1, {"66000.0"})},
        {"close", decimals(18, 1, {"67100.0"})},
        {"volume", decimals(18, 3, {"1.000"})},
        {"ts_venue", timestamps(arrow::TimeUnit::MILLI, {60'000})},
        {"ts_local", timestamps(arrow::TimeUnit::MILLI, {60'000})},
    });

    const auto [bars, error] = read();

    EXPECT_TRUE(bars.empty());
    ASSERT_TRUE(error);
    EXPECT_EQ(error->errc, StoreErrc::invalid_value);
    EXPECT_NE(error->detail.find("row 0"), std::string::npos) << error->detail;
}

TEST_F(BarReaderTest, BarsMustBeInTheOrderTheyClosed) {
    write_bars(path, {minute_bar(670000, 670000, 670000, 670000, 1, 2), minute_bar(670000, 670000, 670000, 670000, 1, 1)}, instrument_scales());

    const auto [bars, error] = read();

    EXPECT_EQ(bars.size(), 1u);
    ASSERT_TRUE(error);
    EXPECT_EQ(error->errc, StoreErrc::time_went_backwards);
}

TEST(BarHistoryTest, DaysOfBarsAreFoundInOrderAndReadAsOne) {
    const auto root = std::filesystem::temp_directory_path() / std::format("libstore_bar_history_{:08x}", std::random_device{}());
    const InstrumentId& btc = BTC_MINUTES.instrument_id();
    const BarSpecification& minutes = BTC_MINUTES.spec();
    const std::chrono::sys_days first{std::chrono::year(2026) / 11 / 1};
    const auto day = [&](const int n) { return store::bar_history_file(root, btc, minutes, first + std::chrono::days(n)); };
    std::filesystem::create_directories(store::recording_directory(root, btc));

    // Written out of order, with a day of no bars between: what the downloader leaves of a day
    // the venue had none of.
    write_bars(day(2), {minute_bar(1, 1, 1, 1, 1, 2 * 1440 + 1)}, instrument_scales());
    write_bars(day(1), {}, instrument_scales());
    write_bars(day(0), {minute_bar(1, 1, 1, 1, 1, 1), minute_bar(2, 2, 2, 2, 1, 2)}, instrument_scales());
    // What is not a day of these bars is left alone: a day under way, another's bars, a
    // recording's file, and a day outside the range.
    std::filesystem::path part = day(3);
    part += ".part";
    write_bars(part, {}, instrument_scales());
    write_bars(store::bar_history_file(root, btc, *BarSpecification::from("1-HOUR-LAST"), first), {}, instrument_scales());
    write_bars(store::recording_directory(root, btc) / "BTCUSDT-LINEAR_trades_20261101_00.parquet", {}, instrument_scales());
    write_bars(day(4), {}, instrument_scales());

    const store::RecordingRange range{.from = first, .until = first + std::chrono::days(4)};
    const auto files = store::find_bar_history(store::recording_directory(root, btc), btc, minutes, range);
    ASSERT_TRUE(files) << files.error().detail;
    EXPECT_EQ(files->days, (std::vector{day(0), day(1), day(2)}));
    EXPECT_EQ(files->incomplete, std::vector{part});

    auto reader = store::ChainedReader<BarReader, BarColumns, std::reference_wrapper<const BarType>>::open(files->days, {}, std::cref(BTC_MINUTES));
    ASSERT_TRUE(reader) << reader.error().detail;
    const auto [bars, error] = read_all(*reader);
    EXPECT_FALSE(error) << error->detail;
    ASSERT_EQ(bars.size(), 3u);
    EXPECT_EQ(bars[0].ts_venue(), std::chrono::milliseconds(1min));
    EXPECT_EQ(bars[2].ts_venue(), std::chrono::milliseconds(std::chrono::minutes(2 * 1440 + 1)));
    EXPECT_EQ(&bars[2].bar_type(), &BTC_MINUTES);

    // No directory is a failure, not no days.
    EXPECT_FALSE(store::find_bar_history(root / "nothing", btc, minutes));
    std::filesystem::remove_all(root);
}
