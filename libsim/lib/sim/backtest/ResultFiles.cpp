#include "sim/backtest/ResultFiles.h"

#include <chrono>
#include <format>
#include <fstream>
#include <string>
#include <system_error>

#include "model/position/PositionSide.h"

namespace scoof::sim {
    namespace {
        std::string utc(const std::chrono::milliseconds time) {
            return std::format("{:%FT%T}Z", std::chrono::sys_time<std::chrono::milliseconds>(time));
        }

        std::unexpected<ResultsError> unwritable(const ResultsErrc errc, const std::filesystem::path& path) {
            return std::unexpected(ResultsError{.errc = errc, .detail = std::format("{} cannot be written", path.string())});
        }
    }

    std::expected<void, ResultsError> write_results(const std::filesystem::path& directory, const BacktestResult& result) {
        std::error_code failed;
        std::filesystem::create_directories(directory, failed);
        if (failed) {
            return unwritable(ResultsErrc::unwritable_directory, directory);
        }

        // Opened as binary, so that their lines end in LF on Windows too, as on every other OS.
        const std::filesystem::path trades_path = directory / "trades.csv";
        std::ofstream trades(trades_path, std::ios::binary | std::ios::trunc);
        trades << "instrument,side,quantity,opened_ms,closed_ms,opened,closed,entry_price,exit_price,profit,commission,net,fills,open\n";
        for (const RoundTrip& trade: result.trades) {
            const auto net = trade.net();
            trades << std::format("{},{},{},{},{},{},{},{:.10g},{:.10g},{},{},{},{},{}\n", trade.instrument.value(), to_string(trade.side),
                                  trade.quantity, trade.opened.count(), trade.closed.count(), utc(trade.opened), utc(trade.closed), trade.entry_price, trade.exit_price,
                                  trade.profit, trade.commission, net ? std::format("{}", *net) : "", trade.fills, trade.open ? "true" : "false");
        }
        trades.flush();
        if (!trades) {
            return unwritable(ResultsErrc::unwritable_file, trades_path);
        }

        const std::filesystem::path equity_path = directory / "equity.csv";
        std::ofstream equity(equity_path, std::ios::binary | std::ios::trunc);
        equity << "venue,ts_ms,time,currency,balance,equity\n";
        for (const VenueResult& venue: result.venues) {
            for (const EquityPoint& point: venue.equity) {
                equity << std::format("{},{},{},{},{},{}\n", venue.venue, point.ts.count(), utc(point.ts), point.currency, point.balance, point.equity);
            }
        }
        equity.flush();
        if (!equity) {
            return unwritable(ResultsErrc::unwritable_file, equity_path);
        }
        return {};
    }
}
