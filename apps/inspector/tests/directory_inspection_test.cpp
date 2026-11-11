// Tests for inspect_directory() and parquet_directories(): a directory's Parquet files, in the
// order of their periods, and what of them does not hold together.

#include <gtest/gtest.h>

#include <chrono>
#include <filesystem>
#include <string>
#include <vector>

#include "inspector/DirectoryInspection.h"
#include "inspector/Finding.h"
#include "inspector/FindingKind.h"
#include "model/bar/BarType.h"
#include "store/writer/BarOptions.h"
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

    std::vector<std::string> names(const DirectoryInspection& inspection) {
        std::vector<std::string> out;
        for (const auto& file: inspection.files) {
            out.push_back(file.path.filename().string());
        }
        return out;
    }

    std::vector<FindingKind> kinds(const DirectoryInspection& inspection) {
        std::vector<FindingKind> out;
        for (const auto& finding: inspection.findings) {
            out.push_back(finding.kind);
        }
        return out;
    }
}

TEST(DirectoryInspectionTest, FilesOfOneInstrumentHoldTogether) {
    const TempDirectory root("inspector_together");
    const auto directory = root.path() / "BTC-USDT-SWAP.OKX";
    std::filesystem::create_directories(directory);
    write_trades(directory / "BTC-USDT-SWAP_trades_20261101_11.parquet", perpetual(), {3'600'000ms});
    write_trades(directory / "BTC-USDT-SWAP_trades_20261101_10.parquet", perpetual(), {0ms, 1'000ms});
    write_trades(directory / "BTC-USDT-SWAP_quotes_20261101_10.parquet", perpetual(), {0ms});
    write_trades(directory / "BTC-USDT-SWAP_trades_20261101_10-1.parquet", perpetual(), {2'000ms});
    write_text(directory / "notes.txt", "not a Parquet file, so not looked at");

    const DirectoryInspection inspection = inspect_directory(directory);
    // By period, of whatever kind, then by name: a file after the first of its period after it.
    EXPECT_EQ(names(inspection), (std::vector<std::string>{"BTC-USDT-SWAP_quotes_20261101_10.parquet", "BTC-USDT-SWAP_trades_20261101_10.parquet",
                                                           "BTC-USDT-SWAP_trades_20261101_10-1.parquet", "BTC-USDT-SWAP_trades_20261101_11.parquet"}));
    EXPECT_TRUE(inspection.findings.empty()) << inspection.findings.front().detail;
    EXPECT_TRUE(inspection.unfinished.empty());
}

TEST(DirectoryInspectionTest, SaysWhatDoesNotHoldTogether) {
    const TempDirectory root("inspector_apart");
    const auto directory = root.path() / "BTC-USDT-SWAP.OKX";
    std::filesystem::create_directories(directory);
    // Of before files held their instrument; then as listed; then a tick size smaller.
    write_trades(directory / "BTC-USDT-SWAP_trades_20261101_08.parquet", perpetual(), {0ms}, scoof::store::ParquetWriterOptions{});
    write_trades(directory / "BTC-USDT-SWAP_trades_20261101_09.parquet", perpetual(), {0ms}, scoof::store::ParquetWriterOptions{});
    write_trades(directory / "BTC-USDT-SWAP_trades_20261101_10.parquet", perpetual(), {0ms});
    write_trades(directory / "BTC-USDT-SWAP_trades_20261101_11.parquet", perpetual("BTC-USDT-SWAP.OKX", 1), {0ms});
    // Of another instrument, in this one's directory.
    write_trades(directory / "BTC-USDT-SWAP_trades_20261101_12.parquet", perpetual("ETH-USDT-SWAP.OKX", 1), {0ms});
    // Cut short, and still being written.
    write_text(directory / "BTC-USDT-SWAP_trades_20261101_13.parquet", "PAR1, then nothing");
    write_text(directory / "BTC-USDT-SWAP_trades_20261101_14.parquet.part", "PAR1");
    // An instrument the model refuses: of a version it does not know.
    auto refused = scoof::store::instrument_options<scoof::TradeTick>(perpetual("BTC-USDT-SWAP.OKX", 1));
    for (auto& [key, value]: refused.metadata) {
        if (key == "scoof.instrument.version") {
            value = "9";
        }
    }
    write_trades(directory / "BTC-USDT-SWAP_trades_20261101_15.parquet", perpetual(), {0ms}, refused);

    const DirectoryInspection inspection = inspect_directory(directory);
    EXPECT_EQ(inspection.files.size(), 7u);
    ASSERT_EQ(inspection.unfinished.size(), 1u);
    EXPECT_EQ(inspection.unfinished.front().filename(), "BTC-USDT-SWAP_trades_20261101_14.parquet.part");
    ASSERT_EQ(kinds(inspection), (std::vector{FindingKind::unfinished, FindingKind::instrument_changed, FindingKind::other_instrument, FindingKind::instrument_changed,
                                              FindingKind::unreadable, FindingKind::refused_instrument, FindingKind::instrument_changed, FindingKind::no_instrument}));
    const auto& findings = inspection.findings;
    EXPECT_EQ(findings[1].file, "BTC-USDT-SWAP_trades_20261101_11.parquet");
    EXPECT_EQ(findings[1].detail, "since BTC-USDT-SWAP_trades_20261101_10.parquet: price_increment 0.10 -> 0.01");
    EXPECT_EQ(findings[2].file, "BTC-USDT-SWAP_trades_20261101_12.parquet");
    EXPECT_EQ(findings[2].detail, "of ETH-USDT-SWAP.OKX, in the directory of BTC-USDT-SWAP.OKX");
    EXPECT_EQ(findings[3].detail, "since BTC-USDT-SWAP_trades_20261101_11.parquet: id BTC-USDT-SWAP.OKX -> ETH-USDT-SWAP.OKX");
    EXPECT_EQ(findings[4].file, "BTC-USDT-SWAP_trades_20261101_13.parquet");
    EXPECT_EQ(findings[5].file, "BTC-USDT-SWAP_trades_20261101_15.parquet");
    EXPECT_NE(findings[5].detail.find("scoof.instrument.version"), std::string::npos) << findings[5].detail;
    EXPECT_NE(findings[6].detail.find("version 1 -> 9"), std::string::npos) << findings[6].detail;
    EXPECT_EQ(findings[7].file, "BTC-USDT-SWAP_trades_20261101_08.parquet");
    EXPECT_EQ(findings[7].detail, "2 of 7 files, written before files held their instrument");
    // Of these, only the file cut short and the instrument refused fail the files.
    std::size_t failures = 0;
    for (const auto& finding: findings) {
        failures += is_failure(finding.kind) ? 1 : 0;
    }
    EXPECT_EQ(failures, 2u);
}

TEST(DirectoryInspectionTest, FindsEveryDirectoryOfParquetFiles) {
    const TempDirectory root("inspector_tree");
    std::filesystem::create_directories(root.path() / "BTC-USDT-SWAP.OKX");
    std::filesystem::create_directories(root.path() / "ETHUSDT-LINEAR.BYBIT");
    std::filesystem::create_directories(root.path() / "empty" / "deeper");
    std::filesystem::create_directories(root.path() / "nested" / "BTCUSDT-SPOT.BYBIT");
    write_trades(root.path() / "BTC-USDT-SWAP.OKX" / "BTC-USDT-SWAP_trades_20261101_10.parquet", perpetual(), {0ms});
    write_text(root.path() / "ETHUSDT-LINEAR.BYBIT" / "ETHUSDT-LINEAR_trades_20261101_10.parquet.part", "PAR1");
    write_text(root.path() / "nested" / "BTCUSDT-SPOT.BYBIT" / "BTCUSDT-SPOT_trades_20261101_10.parquet", "");
    write_text(root.path() / "empty" / "deeper" / "instruments_1.json", "{}");

    EXPECT_EQ(parquet_directories(root.path()), (std::vector{root.path() / "BTC-USDT-SWAP.OKX", root.path() / "ETHUSDT-LINEAR.BYBIT", root.path() / "nested" / "BTCUSDT-SPOT.BYBIT"}));
    // A directory given that holds files itself is among them.
    EXPECT_EQ(parquet_directories(root.path() / "BTC-USDT-SWAP.OKX"), std::vector{root.path() / "BTC-USDT-SWAP.OKX"});
    EXPECT_TRUE(parquet_directories(root.path() / "empty").empty());
    // Of a root given with "..", without it.
    EXPECT_EQ(parquet_directories(root.path() / "empty" / ".." / "BTC-USDT-SWAP.OKX"), std::vector{(root.path() / "BTC-USDT-SWAP.OKX").lexically_normal()});
}

TEST(DirectoryInspectionTest, BarsMustBeOfTheirFilesInstrumentAndName) {
    const TempDirectory root("inspector_bars");
    const auto directory = root.path() / "BTC-USDT-SWAP.OKX";
    std::filesystem::create_directories(directory);
    const auto minutes = *scoof::BarType::from("BTC-USDT-SWAP.OKX-1-MINUTE-LAST-EXTERNAL");
    const auto hours = *scoof::BarType::from("BTC-USDT-SWAP.OKX-1-HOUR-LAST-EXTERNAL");
    // As the downloader writes them.
    write_bars(directory / "BTC-USDT-SWAP_bars_1-MINUTE-LAST_20261101_00.parquet", perpetual(), minutes, 60'000ms);
    // Of hours, named for minutes.
    write_bars(directory / "BTC-USDT-SWAP_bars_1-MINUTE-LAST_20261102_00.parquet", perpetual(), hours, 3'600'000ms);
    // Of bars of another instrument than its own.
    auto other = scoof::store::bar_options(perpetual(), minutes);
    for (auto& [key, value]: other.metadata) {
        if (key == "scoof.bars.type") {
            value = "ETH-USDT-SWAP.OKX-1-MINUTE-LAST-EXTERNAL";
        }
    }
    write_bars(directory / "BTC-USDT-SWAP_bars_1-MINUTE-LAST_20261103_00.parquet", perpetual(), minutes, 60'000ms, other);
    // Of a bar type that is none.
    auto none = scoof::store::bar_options(perpetual(), minutes);
    for (auto& [key, value]: none.metadata) {
        if (key == "scoof.bars.type") {
            value = "minutes";
        }
    }
    write_bars(directory / "BTC-USDT-SWAP_bars_1-MINUTE-LAST_20261104_00.parquet", perpetual(), minutes, 60'000ms, none);

    const DirectoryInspection inspection = inspect_directory(directory);
    ASSERT_EQ(kinds(inspection), (std::vector{FindingKind::other_bars, FindingKind::other_bars, FindingKind::refused_bars}));
    EXPECT_EQ(inspection.findings[0].file, "BTC-USDT-SWAP_bars_1-MINUTE-LAST_20261102_00.parquet");
    EXPECT_EQ(inspection.findings[0].detail, "of BTC-USDT-SWAP.OKX-1-HOUR-LAST-EXTERNAL bars, named as if of others");
    EXPECT_EQ(inspection.findings[1].file, "BTC-USDT-SWAP_bars_1-MINUTE-LAST_20261103_00.parquet");
    EXPECT_EQ(inspection.findings[1].detail, "of BTC-USDT-SWAP.OKX, bars of ETH-USDT-SWAP.OKX-1-MINUTE-LAST-EXTERNAL");
    EXPECT_EQ(inspection.findings[2].file, "BTC-USDT-SWAP_bars_1-MINUTE-LAST_20261104_00.parquet");
    EXPECT_TRUE(is_failure(inspection.findings[2].kind));
}
