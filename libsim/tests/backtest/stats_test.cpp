// Tests for what a backtest's results are summed up as: the statistics of its round trips and
// of its equity curve, and the files they are written to.

#include <gtest/gtest.h>

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <random>
#include <string>
#include <vector>

#include "model/domain/InstrumentId.h"
#include "model/domain/Money.h"
#include "model/domain/Quantity.h"
#include "model/position/PositionSide.h"
#include "sim/backtest/BacktestResult.h"
#include "sim/backtest/EquityPoint.h"
#include "sim/backtest/EquityStats.h"
#include "sim/backtest/ResultFiles.h"
#include "sim/backtest/ResultsErrc.h"
#include "sim/backtest/RoundTrip.h"
#include "sim/backtest/TradeStats.h"
#include "sim/backtest/VenueResult.h"

namespace {
    using scoof::Money;
    using scoof::PositionSide;
    using scoof::Quantity;
    using scoof::sim::EquityPoint;
    using scoof::sim::equity_stats;
    using scoof::sim::RoundTrip;
    using scoof::sim::trade_stats;
    using namespace std::chrono_literals;

    // A round trip of SOLUSDT-PERP.BINANCE that made `profit` cents before `commission` cents,
    // held `held`.
    RoundTrip trip(const std::int64_t profit, const std::int64_t commission, const std::chrono::milliseconds held, const bool open = false) {
        return RoundTrip{.instrument = *scoof::InstrumentId::from("SOLUSDT-PERP.BINANCE"),
                         .side = PositionSide::Long,
                         .quantity = Quantity(1000, 3),
                         .opened = 1000s,
                         .closed = 1000s + held,
                         .entry_price = 100.0,
                         .exit_price = 101.0,
                         .profit = Money(profit, 2),
                         .commission = Money(commission, 2),
                         .fills = 2,
                         .open = open};
    }

    EquityPoint point(const int at, const std::int64_t equity, const std::string& currency = "USDT") {
        return EquityPoint{.ts = std::chrono::seconds(at), .currency = currency, .balance = Money(100000, 2), .equity = Money(equity, 2)};
    }

    std::string contents_of(const std::filesystem::path& path) {
        std::ifstream file(path, std::ios::binary);
        return std::string(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
    }
}

TEST(TradeStatsTest, CountsWhatClosedByItsNet) {
    const std::vector<RoundTrip> trades{
        trip(1000, 100, 10s),      // +9.00
        trip(300, 100, 20s),       // +2.00
        trip(-400, 100, 30s),      // -5.00
        trip(100, 100, 40s),       // nothing either way
        trip(5000, 100, 99s, true), // still open: not counted
    };
    const auto stats = trade_stats(trades);
    EXPECT_EQ(stats.closed, 4u);
    EXPECT_EQ(stats.open, 1u);
    EXPECT_EQ(stats.won, 2u);
    EXPECT_EQ(stats.lost, 1u);
    EXPECT_DOUBLE_EQ(stats.net, 6.0);
    EXPECT_DOUBLE_EQ(stats.won_total, 11.0);
    EXPECT_DOUBLE_EQ(stats.lost_total, 5.0);
    EXPECT_DOUBLE_EQ(stats.best, 9.0);
    EXPECT_DOUBLE_EQ(stats.worst, -5.0);
    EXPECT_DOUBLE_EQ(stats.commissions, 4.0);
    EXPECT_EQ(stats.held, 25s);
    EXPECT_DOUBLE_EQ(stats.win_rate(), 0.5);
    EXPECT_DOUBLE_EQ(stats.average_win(), 5.5);
    EXPECT_DOUBLE_EQ(stats.average_loss(), 5.0);
    ASSERT_TRUE(stats.profit_factor());
    EXPECT_DOUBLE_EQ(*stats.profit_factor(), 2.2);
}

TEST(TradeStatsTest, OfNothingOrOfNoLossesItDividesByNothing) {
    const auto none = trade_stats({});
    EXPECT_EQ(none.closed, 0u);
    EXPECT_EQ(none.win_rate(), 0.0);
    EXPECT_EQ(none.average_win(), 0.0);
    EXPECT_FALSE(none.profit_factor());

    const std::vector<RoundTrip> winners{trip(1000, 0, 10s), trip(500, 0, 10s)};
    const auto won = trade_stats(winners);
    EXPECT_DOUBLE_EQ(won.win_rate(), 1.0);
    EXPECT_FALSE(won.profit_factor()); // nothing was lost to set the winnings against
    EXPECT_DOUBLE_EQ(won.worst, 5.0);  // the least of them, when none lost
}

TEST(EquityStatsTest, TellsWhereACurveWentAndItsLargestFall) {
    // Up to 1100, down to 950, up to 1200, down to 1150: the largest fall is from 1100.
    const std::vector<EquityPoint> curve{point(0, 100000), point(1, 110000), point(2, 95000), point(3, 120000), point(4, 115000)};
    const auto stats = equity_stats(curve);
    ASSERT_EQ(stats.size(), 1u);
    EXPECT_EQ(stats[0].currency, "USDT");
    EXPECT_EQ(stats[0].first, Money(100000, 2));
    EXPECT_EQ(stats[0].last, Money(115000, 2));
    EXPECT_EQ(stats[0].low, Money(95000, 2));
    EXPECT_EQ(stats[0].high, Money(120000, 2));
    EXPECT_EQ(stats[0].max_drawdown, Money(15000, 2));
    EXPECT_EQ(stats[0].points, 5u);
}

TEST(EquityStatsTest, EachCurrencyHasItsOwn) {
    const std::vector<EquityPoint> curve{point(0, 100000), point(0, 500, "BTC"), point(1, 90000), point(1, 700, "BTC")};
    const auto stats = equity_stats(curve);
    ASSERT_EQ(stats.size(), 2u);
    EXPECT_EQ(stats[0].currency, "USDT");
    EXPECT_EQ(stats[0].max_drawdown, Money(10000, 2));
    EXPECT_EQ(stats[1].currency, "BTC");
    EXPECT_EQ(stats[1].max_drawdown, Money(0, 2));
    EXPECT_EQ(stats[1].last, Money(700, 2));
    EXPECT_TRUE(equity_stats({}).empty());
}

TEST(ResultFilesTest, WritesTheRoundTripsAndTheEquityCurveAsCsv) {
    scoof::sim::BacktestResult result;
    result.trades = {trip(1000, 100, 10s), trip(-400, 100, 30s, true)};
    result.venues.push_back(scoof::sim::VenueResult{.venue = "BINANCE", .balances = {}, .max_drawdowns = {}, .funding = {}, .equity = {point(0, 100000), point(60, 100900)}, .stats = {}});

    const auto directory = std::filesystem::temp_directory_path() / std::format("libsim_results_{:08x}", std::random_device{}()) / "run";
    const auto written = scoof::sim::write_results(directory, result);
    ASSERT_TRUE(written) << written.error().detail;

    EXPECT_EQ(contents_of(directory / "trades.csv"),
              "instrument,side,quantity,opened_ms,closed_ms,opened,closed,entry_price,exit_price,profit,commission,net,fills,open\n"
              "SOLUSDT-PERP.BINANCE,long,1.000,1000000,1010000,1970-01-01T00:16:40.000Z,1970-01-01T00:16:50.000Z,100,101,10.00,1.00,9.00,2,false\n"
              "SOLUSDT-PERP.BINANCE,long,1.000,1000000,1030000,1970-01-01T00:16:40.000Z,1970-01-01T00:17:10.000Z,100,101,-4.00,1.00,-5.00,2,true\n");
    EXPECT_EQ(contents_of(directory / "equity.csv"),
              "venue,ts_ms,time,currency,balance,equity\n"
              "BINANCE,0,1970-01-01T00:00:00.000Z,USDT,1000.00,1000.00\n"
              "BINANCE,60000,1970-01-01T00:01:00.000Z,USDT,1000.00,1009.00\n");
    std::filesystem::remove_all(directory.parent_path());
}

TEST(ResultFilesTest, ADirectoryThatCannotBeMadeIsSaid) {
    // A file where the directory should be.
    const auto blocker = std::filesystem::temp_directory_path() / std::format("libsim_results_{:08x}", std::random_device{}());
    std::ofstream(blocker) << "in the way";
    const auto refused = scoof::sim::write_results(blocker / "run", scoof::sim::BacktestResult{});
    ASSERT_FALSE(refused);
    EXPECT_EQ(refused.error().errc, scoof::sim::ResultsErrc::unwritable_directory);
    std::filesystem::remove(blocker);
}

TEST(ResultFilesTest, AFileThatCannotBeWrittenLeavesTheResultsBeforeAsTheyWere) {
    // A run's results, and a directory in the way of the next one's curve, as a full disk would
    // fail it midway: neither of the files before is replaced, nor cut short.
    const auto directory = std::filesystem::temp_directory_path() / std::format("libsim_results_{:08x}", std::random_device{}());
    std::filesystem::create_directories(directory / "equity.csv.part");
    std::ofstream(directory / "trades.csv", std::ios::binary) << "the trades before\n";
    std::ofstream(directory / "equity.csv", std::ios::binary) << "the curve before\n";
    scoof::sim::BacktestResult result;
    result.trades = {trip(1000, 100, 10s)};

    const auto refused = scoof::sim::write_results(directory, result);
    ASSERT_FALSE(refused);
    EXPECT_EQ(refused.error().errc, scoof::sim::ResultsErrc::unwritable_file);
    EXPECT_EQ(contents_of(directory / "trades.csv"), "the trades before\n");
    EXPECT_EQ(contents_of(directory / "equity.csv"), "the curve before\n");
    EXPECT_FALSE(std::filesystem::exists(directory / "trades.csv.part")); // given up, not left behind
    EXPECT_TRUE(std::filesystem::is_directory(directory / "equity.csv.part")); // not its to remove
    std::filesystem::remove_all(directory);
}

TEST(ResultFilesTest, ResultsThereAlreadyAreReplaced) {
    const auto directory = std::filesystem::temp_directory_path() / std::format("libsim_results_{:08x}", std::random_device{}());
    std::filesystem::create_directories(directory);
    std::ofstream(directory / "trades.csv", std::ios::binary) << "the trades before\n";
    std::ofstream(directory / "equity.csv", std::ios::binary) << "the curve before\n";

    const auto written = scoof::sim::write_results(directory, scoof::sim::BacktestResult{});
    ASSERT_TRUE(written) << written.error().detail;
    EXPECT_EQ(contents_of(directory / "trades.csv"), "instrument,side,quantity,opened_ms,closed_ms,opened,closed,entry_price,exit_price,profit,commission,net,fills,open\n");
    EXPECT_EQ(contents_of(directory / "equity.csv"), "venue,ts_ms,time,currency,balance,equity\n");
    EXPECT_FALSE(std::filesystem::exists(directory / "trades.csv.part"));
    EXPECT_FALSE(std::filesystem::exists(directory / "equity.csv.part"));
    std::filesystem::remove_all(directory);
}
