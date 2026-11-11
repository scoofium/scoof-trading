// Tests for parse_csv_options(): scoof_csv's command line.

#include <gtest/gtest.h>

#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

#include "csv/CsvErrc.h"
#include "csv/CsvToolOptions.h"
#include "store/csv/CsvTimes.h"

namespace {
    using scoof::csv::CsvErrc;

    auto parse(const std::vector<std::string_view>& args) {
        return scoof::csv::parse_csv_options(args);
    }

    CsvErrc errc(const std::vector<std::string_view>& args) {
        const auto options = parse(args);
        EXPECT_FALSE(options);
        return options ? CsvErrc::unknown_option : options.error().errc;
    }
}

TEST(CsvOptionsTest, NeedsOnlyAFile) {
    const auto options = parse({"a.parquet"});
    ASSERT_TRUE(options) << options.error().detail;
    EXPECT_EQ(options->files, std::vector<std::filesystem::path>{"a.parquet"});
    EXPECT_TRUE(options->dump.columns.empty());
    EXPECT_FALSE(options->dump.head);
    EXPECT_TRUE(options->dump.header);
    EXPECT_EQ(options->dump.times, scoof::store::CsvTimes::iso);
    EXPECT_FALSE(options->help);
}

TEST(CsvOptionsTest, TakesEachOption) {
    const auto options = parse({"a.parquet", "--head", "10", "--columns", "ts_venue,price", "--no-header", "--epoch", "b.parquet"});
    ASSERT_TRUE(options) << options.error().detail;
    EXPECT_EQ(options->files, (std::vector<std::filesystem::path>{"a.parquet", "b.parquet"}));
    EXPECT_EQ(options->dump.head, 10u);
    EXPECT_EQ(options->dump.columns, (std::vector<std::string>{"ts_venue", "price"}));
    EXPECT_FALSE(options->dump.header);
    EXPECT_EQ(options->dump.times, scoof::store::CsvTimes::epoch_ms);
}

TEST(CsvOptionsTest, AfterTwoDashesEverythingIsAFile) {
    const auto options = parse({"--", "--epoch"});
    ASSERT_TRUE(options) << options.error().detail;
    EXPECT_EQ(options->files, std::vector<std::filesystem::path>{"--epoch"});
    EXPECT_EQ(options->dump.times, scoof::store::CsvTimes::iso);
}

TEST(CsvOptionsTest, HelpNeedsNoFile) {
    const auto options = parse({"-h"});
    ASSERT_TRUE(options) << options.error().detail;
    EXPECT_TRUE(options->help);
}

TEST(CsvOptionsTest, RefusesWhatItCannotTake) {
    EXPECT_EQ(errc({}), CsvErrc::missing_value);
    EXPECT_EQ(errc({"a.parquet", "--head"}), CsvErrc::missing_value);
    EXPECT_EQ(errc({"a.parquet", "--head", "-1"}), CsvErrc::invalid_value);
    EXPECT_EQ(errc({"a.parquet", "--head", "ten"}), CsvErrc::invalid_value);
    EXPECT_EQ(errc({"a.parquet", "--columns", ""}), CsvErrc::invalid_value);
    EXPECT_EQ(errc({"a.parquet", "--columns", "price,,size"}), CsvErrc::invalid_value);
    EXPECT_EQ(errc({"a.parquet", "--columns", "price,price"}), CsvErrc::conflict);
    EXPECT_EQ(errc({"a.parquet", "--tail", "5"}), CsvErrc::unknown_option);
}
