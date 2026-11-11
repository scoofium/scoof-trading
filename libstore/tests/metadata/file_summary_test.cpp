// Tests for read_file_summary(): what a Parquet file's footer says of it, its columns and their
// times among it, without reading its rows.

#include <gtest/gtest.h>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <string_view>

#include "model/domain/Currency.h"
#include "model/domain/InstrumentId.h"
#include "model/domain/Price.h"
#include "model/domain/Quantity.h"
#include "model/domain/Timestamp.h"
#include "model/instrument/CryptoPerpetual.h"
#include "model/instrument/Instrument.h"
#include "model/instrument/InstrumentSpec.h"
#include "model/tick/AggressorSide.h"
#include "model/tick/TradeTick.h"
#include "store/StoreErrc.h"
#include "store/metadata/ColumnSummary.h"
#include "store/metadata/FileMetadata.h"
#include "store/metadata/FileSummary.h"
#include "store/writer/InstrumentOptions.h"
#include "store/writer/ParquetWriter.h"
#include "support/parquet_files.h"

namespace {
    using namespace scoof;
    using namespace std::chrono_literals;
    using Milliseconds = std::chrono::sys_time<std::chrono::milliseconds>;

    Instrument perpetual() {
        const auto spec = InstrumentSpec::from(*InstrumentId::from("BTC-USDT-SWAP.OKX"), Price<>(10, 2), Quantity<>(1, 2), Quantity<>(1, 2));
        return *CryptoPerpetual::from(*spec, *Currency::from(8, "BTC"), *Currency::from(6, "USDT"), *Currency::from(6, "USDT"), Quantity<>(1, 2));
    }

    const store::ColumnSummary* column(const store::FileSummary& summary, const std::string_view name) {
        for (const auto& each: summary.columns) {
            if (each.name == name) {
                return &each;
            }
        }
        ADD_FAILURE() << "no column " << name;
        return nullptr;
    }
}

TEST(FileSummaryTest, AWrittenFileSaysItsRowsColumnsAndTimes) {
    const auto path = store::test::temp_path("libstore_file_summary");
    const Instrument instrument = perpetual();
    {
        auto writer = store::ParquetWriter<TradeTick>::create(path, store::instrument_options<TradeTick>(instrument));
        ASSERT_TRUE(writer) << writer.error().detail;
        // Out of order, so that the least and the greatest are not the first and the last.
        for (const auto at: {61'000ms, 60'000ms, 62'500ms}) {
            const auto trade = TradeTick::from(spec_of(instrument).id(), Price<>(6700010, 2), Quantity<>(5, 2), AggressorSide::Buyer, "1", at, at + 7ms);
            ASSERT_TRUE(trade);
            ASSERT_TRUE(writer->write(*trade));
        }
        ASSERT_TRUE(writer->close());
    }

    const auto summary = store::read_file_summary(path);
    ASSERT_TRUE(summary) << summary.error().detail;
    EXPECT_EQ(summary->rows, 3);
    EXPECT_EQ(summary->row_groups, 1);
    EXPECT_NE(summary->created_by.find("parquet"), std::string::npos) << summary->created_by;
    EXPECT_EQ(summary->columns.size(), 7u);
    EXPECT_EQ(store::metadata_value(summary->metadata, "scoof.instrument.id"), "BTC-USDT-SWAP.OKX");

    const auto* price = column(*summary, "price");
    ASSERT_TRUE(price);
    EXPECT_EQ(price->type, "DECIMAL(18, 2)");
    EXPECT_EQ(price->scale, 2);
    EXPECT_GT(price->compressed_bytes, 0);
    EXPECT_GT(price->uncompressed_bytes, 0);
    EXPECT_EQ(price->compression, "zstd");
    EXPECT_FALSE(price->encodings.empty());
    EXPECT_EQ(price->nulls, 0);
    EXPECT_FALSE(price->times);

    const auto* instrument_column = column(*summary, "instrument");
    ASSERT_TRUE(instrument_column);
    EXPECT_EQ(instrument_column->type, "STRING");
    EXPECT_FALSE(instrument_column->scale);

    const auto* venue = column(*summary, "ts_venue");
    ASSERT_TRUE(venue);
    EXPECT_EQ(venue->type, "TIMESTAMP(ms, UTC)");
    ASSERT_TRUE(venue->times);
    EXPECT_EQ(venue->times->least, Milliseconds(60'000ms));
    EXPECT_EQ(venue->times->greatest, Milliseconds(62'500ms));
    const auto* local = column(*summary, "ts_local");
    ASSERT_TRUE(local);
    ASSERT_TRUE(local->times);
    EXPECT_EQ(local->times->least, Milliseconds(60'007ms));
    std::filesystem::remove(path);
}

TEST(FileSummaryTest, TimesAreOfEveryRowGroupInAnyUnit) {
    const auto path = store::test::temp_path("libstore_file_summary_groups");
    // Microseconds, in row groups of two rows; and an integer column of times, as older files
    // kept them, which says nothing of the time it is.
    store::test::write_parquet(path,
                               {{"ts_event", store::test::timestamps(arrow::TimeUnit::MICRO, {5'000'999, 1'000'000, std::nullopt, 9'000'500, 3'000'000})},
                                {"ts_init", store::test::int64s({1, 2, 3, 4, 5})}},
                               2);
    const auto summary = store::read_file_summary(path);
    ASSERT_TRUE(summary) << summary.error().detail;
    EXPECT_EQ(summary->rows, 5);
    EXPECT_EQ(summary->row_groups, 3);
    const auto* event = column(*summary, "ts_event");
    ASSERT_TRUE(event);
    EXPECT_EQ(event->type, "TIMESTAMP(us)");
    ASSERT_TRUE(event->times);
    EXPECT_EQ(event->times->least, Milliseconds(1'000ms));
    EXPECT_EQ(event->times->greatest, Milliseconds(9'000ms));
    EXPECT_EQ(event->nulls, 1);
    const auto* init = column(*summary, "ts_init");
    ASSERT_TRUE(init);
    EXPECT_EQ(init->type, "INT64");
    EXPECT_FALSE(init->times);
    std::filesystem::remove(path);
}

TEST(FileSummaryTest, AFileOfNoRowsHasNoTimes) {
    const auto path = store::test::temp_path("libstore_file_summary_empty");
    {
        auto writer = store::ParquetWriter<TradeTick>::create(path, store::instrument_options<TradeTick>(perpetual()));
        ASSERT_TRUE(writer) << writer.error().detail;
        ASSERT_TRUE(writer->close());
    }
    const auto summary = store::read_file_summary(path);
    ASSERT_TRUE(summary) << summary.error().detail;
    EXPECT_EQ(summary->rows, 0);
    const auto* venue = column(*summary, "ts_venue");
    ASSERT_TRUE(venue);
    EXPECT_FALSE(venue->times);
    std::filesystem::remove(path);
}

TEST(FileSummaryTest, AFileNoneOfParquetsIsAFailure) {
    const auto path = store::test::temp_path("libstore_file_summary_garbage");
    std::ofstream(path) << "not parquet";
    const auto garbage = store::read_file_summary(path);
    ASSERT_FALSE(garbage);
    EXPECT_EQ(garbage.error().errc, store::StoreErrc::open_failed);
    std::filesystem::remove(path);
}
