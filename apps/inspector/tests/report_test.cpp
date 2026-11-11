// Tests for file_report() and directory_report(): what the inspector prints.

#include <gtest/gtest.h>

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <filesystem>
#include <string>
#include <string_view>

#include "inspector/DirectoryInspection.h"
#include "inspector/InspectedFile.h"
#include "inspector/Report.h"
#include "inspector/ReportDetail.h"
#include "model/bar/BarType.h"
#include "store/writer/ParquetWriterOptions.h"
#include "support/inspector_files.h"

namespace {
    using namespace std::chrono_literals;
    using namespace scoof::inspector;
    using scoof::inspector::test::perpetual;
    using scoof::inspector::test::TempDirectory;
    using scoof::inspector::test::write_bars;
    using scoof::inspector::test::write_text;
    using scoof::inspector::test::write_trades;

    bool has(const std::string& report, const std::string_view text) {
        return report.find(text) != std::string::npos;
    }

    // The line of `report` that starts with `start` after its indent, without its end; nothing
    // if there is none.
    std::string line_of(const std::string& report, const std::string_view start) {
        for (std::size_t at = 0; at < report.size();) {
            const std::size_t end = std::min(report.find('\n', at), report.size());
            const std::string_view line = std::string_view(report).substr(at, end - at);
            if (const std::size_t text = line.find_first_not_of(' '); text != std::string_view::npos && line.substr(text).starts_with(start)) {
                return std::string(line);
            }
            at = end + 1;
        }
        return {};
    }
}

TEST(ReportTest, AFileSaysItsRowsInstrumentColumnsAndMetadata) {
    const TempDirectory root("inspector_file_report");
    const auto path = root.path() / "BTC-USDT-SWAP_trades_20261101_10.parquet";
    // 2026-11-01 10:00:00.250 and 10:59:59.999, UTC.
    write_trades(path, perpetual(), {1'793'527'200'250ms, 1'793'530'799'999ms});

    const std::string report = file_report(inspect_file(path), ReportDetail{});
    EXPECT_TRUE(report.starts_with(path.string() + "\n")) << report;
    EXPECT_TRUE(has(report, "2 rows in 1 row group")) << report;
    EXPECT_TRUE(has(report, "instrument BTC-USDT-SWAP.OKX, a perpetual, as the model takes it")) << report;
    EXPECT_TRUE(line_of(report, "price_increment ").ends_with(" 0.10")) << report;
    EXPECT_TRUE(line_of(report, "price ").ends_with(" DECIMAL(18, 2)")) << report;
    EXPECT_TRUE(has(report, "TIMESTAMP(ms, UTC)  2026-11-01 10:00:00.250 .. 2026-11-01 10:59:59.999")) << report;
    EXPECT_TRUE(has(report, "--raw shows it")) << report;
    // The costs of the columns only when asked for.
    EXPECT_FALSE(has(report, "zstd")) << report;
    const std::string costs = file_report(inspect_file(path), ReportDetail{.columns = true, .raw = true});
    EXPECT_TRUE(has(costs, "zstd")) << costs;
    EXPECT_FALSE(has(costs, "--raw shows it")) << costs;
}

TEST(ReportTest, AFileOfBarsSaysWhatBarsTheyAre) {
    const TempDirectory root("inspector_bars_report");
    const auto path = root.path() / "BTC-USDT-SWAP_bars_1-MINUTE-LAST_20261101_00.parquet";
    write_bars(path, perpetual(), *scoof::BarType::from("BTC-USDT-SWAP.OKX-1-MINUTE-LAST-EXTERNAL"), 60'000ms);

    const std::string report = file_report(inspect_file(path), ReportDetail{});
    EXPECT_TRUE(has(report, "\n  bars BTC-USDT-SWAP.OKX-1-MINUTE-LAST-EXTERNAL\n")) << report;
    // Said once, not again among the rest of the metadata.
    EXPECT_FALSE(has(report, "scoof.bars.type")) << report;
    // A file of trades has no bars to say.
    const auto trades = root.path() / "trades.parquet";
    write_trades(trades, perpetual(), {0ms});
    EXPECT_FALSE(has(file_report(inspect_file(trades), ReportDetail{}), "  bars ")) << file_report(inspect_file(trades), ReportDetail{});
}

TEST(ReportTest, AFileOfNoInstrumentOrNoneOfParquetsIsSaidSo) {
    const TempDirectory root("inspector_file_report_none");
    const auto old = root.path() / "old.parquet";
    write_trades(old, perpetual(), {0ms}, scoof::store::ParquetWriterOptions{});
    EXPECT_TRUE(has(file_report(inspect_file(old), ReportDetail{}), "no instrument")) << file_report(inspect_file(old), ReportDetail{});

    const auto garbage = root.path() / "garbage.parquet";
    write_text(garbage, "not parquet");
    const std::string report = file_report(inspect_file(garbage), ReportDetail{});
    EXPECT_TRUE(has(report, "unreadable: ")) << report;
}

TEST(ReportTest, ADirectoryListsItsFilesAndFindings) {
    const TempDirectory root("inspector_directory_report");
    const auto directory = root.path() / "BTC-USDT-SWAP.OKX";
    std::filesystem::create_directories(directory);
    write_trades(directory / "BTC-USDT-SWAP_trades_20261101_10.parquet", perpetual(), {1'793'527'200'250ms});
    write_trades(directory / "BTC-USDT-SWAP_trades_20261101_11.parquet", perpetual("BTC-USDT-SWAP.OKX", 1), {1'793'530'800'000ms, 1'793'530'801'000ms});
    write_text(directory / "BTC-USDT-SWAP_trades_20261101_12.parquet.part", "PAR1");

    const std::string report = directory_report(inspect_directory(directory));
    EXPECT_TRUE(has(report, directory.string() + ": 2 files, 3 rows, ")) << report;
    EXPECT_TRUE(has(report, ", of BTC-USDT-SWAP.OKX\n")) << report;
    EXPECT_TRUE(has(report, "BTC-USDT-SWAP_trades_20261101_10.parquet  1 row ")) << report;
    EXPECT_TRUE(has(report, "2026-11-01 11:00:00.000 .. 2026-11-01 11:00:01.000")) << report;
    EXPECT_TRUE(has(report, "unfinished BTC-USDT-SWAP_trades_20261101_12.parquet.part: ")) << report;
    EXPECT_TRUE(has(report, "instrument changed BTC-USDT-SWAP_trades_20261101_11.parquet: since BTC-USDT-SWAP_trades_20261101_10.parquet: price_increment 0.10 -> 0.01"))
        << report;
}
