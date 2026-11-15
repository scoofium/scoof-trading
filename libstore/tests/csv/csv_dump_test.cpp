// Tests for dump_csv(): the rows of Parquet files as CSV, values as they are stored.

#include <gtest/gtest.h>

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

#include "model/domain/Currency.h"
#include "model/domain/InstrumentId.h"
#include "model/domain/Price.h"
#include "model/domain/Quantity.h"
#include "model/instrument/CryptoPerpetual.h"
#include "model/instrument/Instrument.h"
#include "model/instrument/InstrumentSpec.h"
#include "model/tick/AggressorSide.h"
#include "model/tick/TradeTick.h"
#include "store/StoreErrc.h"
#include "store/csv/CsvDump.h"
#include "store/csv/CsvDumpOptions.h"
#include "store/csv/CsvTimes.h"
#include "store/writer/InstrumentOptions.h"
#include "store/writer/ParquetWriter.h"
#include "support/parquet_files.h"

namespace {
    using namespace scoof;
    using namespace std::chrono_literals;
    using store::CsvDumpOptions;
    using store::StoreErrc;
    namespace test = store::test;

    Instrument perpetual() {
        const auto spec = InstrumentSpec::from(*InstrumentId::from("BTC-USDT-SWAP.OKX"), Price<>(10, 2), Quantity<>(1, 2), Quantity<>(1, 2));
        return *CryptoPerpetual::from(*spec, *Currency::from(8, "BTC"), *Currency::from(6, "USDT"), *Currency::from(6, "USDT"), Quantity<>(1, 2));
    }

    // Trades written as the collector writes them, each `size` hundredths at 67000.10, at `at`
    // and 3 ms later by the clock here, in row groups of `row_group_rows`.
    void write_trades(const std::filesystem::path& path, const std::vector<std::chrono::milliseconds>& times, const std::size_t row_group_rows = 64 * 1024) {
        auto options = store::instrument_options<TradeTick>(perpetual());
        options.row_group_rows = row_group_rows;
        auto writer = store::ParquetWriter<TradeTick>::create(path, std::move(options));
        ASSERT_TRUE(writer) << writer.error().detail;
        int id = 0;
        for (const auto at: times) {
            const auto trade = TradeTick::from(spec_of(perpetual()).id(), Price<>(6700010, 2), Quantity<>(5, 2), AggressorSide::Buyer, std::to_string(++id), at, at + 3ms);
            ASSERT_TRUE(trade);
            ASSERT_TRUE(writer->write(*trade));
        }
        ASSERT_TRUE(writer->close());
    }

    struct Dumped final {
        std::expected<std::uint64_t, store::StoreError> rows;
        std::string text;
    };

    Dumped dump(const std::vector<std::filesystem::path>& files, const CsvDumpOptions& options = {}) {
        std::ostringstream out;
        auto rows = store::dump_csv(files, options, out);
        return Dumped{std::move(rows), out.str()};
    }

    class CsvDumpTest: public testing::Test {
    protected:
        void TearDown() override {
            for (const auto& path: paths) {
                std::filesystem::remove(path);
            }
        }

        std::filesystem::path path(const std::string& stem) {
            return paths.emplace_back(test::temp_path(stem));
        }

        std::vector<std::filesystem::path> paths;
    };
}

TEST_F(CsvDumpTest, ARowALineValuesAsStored) {
    const auto file = path("libstore_csv_trades");
    // 2026-11-01 10:00:00.250 UTC.
    write_trades(file, {1'793'527'200'250ms});

    const auto dumped = dump({file});
    ASSERT_TRUE(dumped.rows) << dumped.rows.error().detail;
    EXPECT_EQ(*dumped.rows, 1u);
    EXPECT_EQ(dumped.text, "instrument,price,size,aggressor,trade_id,ts_venue,ts_local\n"
                           "BTC-USDT-SWAP.OKX,67000.10,0.05,buyer,1,2026-11-01T10:00:00.250Z,2026-11-01T10:00:00.253Z\n");

    // As milliseconds, some columns in an order of their own, and no header.
    const auto epoch = dump({file}, CsvDumpOptions{.columns = {"ts_venue", "price"}, .header = false, .times = store::CsvTimes::epoch_ms});
    ASSERT_TRUE(epoch.rows) << epoch.rows.error().detail;
    EXPECT_EQ(epoch.text, "1793527200250,67000.10\n");
}

TEST_F(CsvDumpTest, FilesOneAfterTheOtherUpToTheHead) {
    const auto first = path("libstore_csv_first");
    const auto second = path("libstore_csv_second");
    // Over row groups of two rows.
    write_trades(first, {1'000ms, 2'000ms, 3'000ms}, 2);
    write_trades(second, {4'000ms, 5'000ms}, 2);

    const auto all = dump({first, second}, CsvDumpOptions{.columns = {"ts_venue"}, .times = store::CsvTimes::epoch_ms});
    ASSERT_TRUE(all.rows) << all.rows.error().detail;
    EXPECT_EQ(*all.rows, 5u);
    EXPECT_EQ(all.text, "ts_venue\n1000\n2000\n3000\n4000\n5000\n");

    const auto head = dump({first, second}, CsvDumpOptions{.columns = {"ts_venue"}, .head = 4, .times = store::CsvTimes::epoch_ms});
    ASSERT_TRUE(head.rows) << head.rows.error().detail;
    EXPECT_EQ(*head.rows, 4u);
    EXPECT_EQ(head.text, "ts_venue\n1000\n2000\n3000\n4000\n");

    const auto none = dump({first}, CsvDumpOptions{.head = 0});
    ASSERT_TRUE(none.rows) << none.rows.error().detail;
    EXPECT_EQ(*none.rows, 0u);
    EXPECT_EQ(none.text, "instrument,price,size,aggressor,trade_id,ts_venue,ts_local\n");
}

TEST_F(CsvDumpTest, TextIsQuotedOnlyWhereItMustBeAndOtherTypesAsTheyAre) {
    const auto file = path("libstore_csv_types");
    test::write_parquet(file, {
        {"text", test::strings({"plain", "a,b", "say \"hi\"", std::nullopt, "two\nlines"})},
        {"number", test::doubles({0.1, -2.5e-7, 3.0, 1e300, std::nullopt})},
        {"decimal", test::decimals(18, 8, {"-0.00000025", "1.5", "0", "12345678.00000001", std::nullopt})},
        {"count", test::int64s({-1, 0, 1, 9'000'000'000, std::nullopt})},
        {"flag", test::bools({true, false, std::nullopt, true, false})},
        {"micros", test::timestamps(arrow::TimeUnit::MICRO, {1'500'001, 0, std::nullopt, -1, 2})},
        {"category", test::dictionary_strings({"x", "y", "x", std::nullopt, "x"})},
    });
    const auto dumped = dump({file});
    ASSERT_TRUE(dumped.rows) << dumped.rows.error().detail;
    // The test's timestamps are of no time zone, so their times are of none either.
    EXPECT_EQ(dumped.text, "text,number,decimal,count,flag,micros,category\n"
                           "plain,0.1,-0.00000025,-1,true,1970-01-01T00:00:01.500001,x\n"
                           "\"a,b\",-2.5e-07,1.50000000,0,false,1970-01-01T00:00:00.000000,y\n"
                           "\"say \"\"hi\"\"\",3,0.00000000,1,,,x\n"
                           ",1e+300,12345678.00000001,9000000000,true,1969-12-31T23:59:59.999999,\n"
                           "\"two\nlines\",,,,false,1970-01-01T00:00:00.000002,x\n");
}

TEST_F(CsvDumpTest, FilesOfOtherColumnsAreRefused) {
    const auto trades = path("libstore_csv_refused_trades");
    const auto other = path("libstore_csv_refused_other");
    write_trades(trades, {1'000ms});
    test::write_parquet(other, {{"price", test::int64s({1})}, {"ts_venue", test::int64s({2})}});

    // Of every column, the second file must have the first's.
    const auto every = dump({trades, other});
    ASSERT_FALSE(every.rows);
    EXPECT_EQ(every.rows.error().errc, StoreErrc::columns_differ);
    EXPECT_NE(every.rows.error().detail.find(other.string()), std::string::npos) << every.rows.error().detail;
    // What was written before it stays written.
    EXPECT_TRUE(every.text.starts_with("instrument,")) << every.text;

    // Of a column of another type.
    const auto typed = dump({trades, other}, CsvDumpOptions{.columns = {"price"}});
    ASSERT_FALSE(typed.rows);
    EXPECT_EQ(typed.rows.error().errc, StoreErrc::columns_differ);

    // Of a column it does not have.
    const auto missing = dump({other}, CsvDumpOptions{.columns = {"size"}});
    ASSERT_FALSE(missing.rows);
    EXPECT_EQ(missing.rows.error().errc, StoreErrc::missing_column);

    // Of a nested column, which no line can hold.
    const auto nested = path("libstore_csv_nested");
    test::write_parquet(nested, {{"levels", test::structs({1, 2})}});
    const auto structs = dump({nested});
    ASSERT_FALSE(structs.rows);
    EXPECT_EQ(structs.rows.error().errc, StoreErrc::unsupported_column_type);

    // Of no Parquet at all.
    const auto missing_file = dump({test::temp_path("libstore_csv_not_there")});
    ASSERT_FALSE(missing_file.rows);
    EXPECT_EQ(missing_file.rows.error().errc, StoreErrc::open_failed);
}
