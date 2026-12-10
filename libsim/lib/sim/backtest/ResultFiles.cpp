#include "sim/backtest/ResultFiles.h"

#include <chrono>
#include <format>
#include <fstream>
#include <initializer_list>
#include <ostream>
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

        // Where `path` is written until it is complete.
        std::filesystem::path part_of(const std::filesystem::path& path) {
            std::filesystem::path part = path;
            part += ".part";
            return part;
        }

        // Removes the .part of each of `paths`, given up; what failed is told already.
        void remove_parts(const std::initializer_list<std::filesystem::path> paths) {
            for (const auto& path: paths) {
                std::error_code ignored;
                std::filesystem::remove(part_of(path), ignored);
            }
        }

        // Writes what `rows` puts in a stream as the .part of `path`, removed again if that
        // fails. Opened as binary, so that its lines end in LF on Windows too, as on every other
        // OS. A .part that could not be opened, as a directory of its name, is left: it is not
        // this one's.
        template<typename Rows>
        [[nodiscard]]
        std::expected<void, ResultsError> write_part(const std::filesystem::path& path, Rows rows) {
            std::ofstream file(part_of(path), std::ios::binary | std::ios::trunc);
            if (!file.is_open()) {
                return unwritable(ResultsErrc::unwritable_file, path);
            }
            rows(file);
            file.close();
            if (!file) {
                remove_parts({path});
                return unwritable(ResultsErrc::unwritable_file, path);
            }
            return {};
        }
    }

    std::expected<void, ResultsError> write_results(const std::filesystem::path& directory, const BacktestResult& result) {
        std::error_code failed;
        std::filesystem::create_directories(directory, failed);
        if (failed) {
            return unwritable(ResultsErrc::unwritable_directory, directory);
        }

        const std::filesystem::path trades_path = directory / "trades.csv";
        const auto trades = write_part(trades_path, [&](std::ostream& out) {
            out << "instrument,side,quantity,opened_ms,closed_ms,opened,closed,entry_price,exit_price,profit,commission,net,fills,open\n";
            for (const RoundTrip& trade: result.trades) {
                const auto net = trade.net();
                out << std::format("{},{},{},{},{},{},{},{:.10g},{:.10g},{},{},{},{},{}\n", trade.instrument.value(), to_string(trade.side), trade.quantity,
                                   trade.opened.count(), trade.closed.count(), utc(trade.opened), utc(trade.closed), trade.entry_price, trade.exit_price, trade.profit,
                                   trade.commission, net ? std::format("{}", *net) : "", trade.fills, trade.open ? "true" : "false");
            }
        });
        if (!trades) {
            return trades;
        }
        const std::filesystem::path equity_path = directory / "equity.csv";
        const auto equity = write_part(equity_path, [&](std::ostream& out) {
            out << "venue,ts_ms,time,currency,balance,equity\n";
            for (const VenueResult& venue: result.venues) {
                for (const EquityPoint& point: venue.equity) {
                    out << std::format("{},{},{},{},{},{}\n", venue.venue, point.ts.count(), utc(point.ts), point.currency, point.balance, point.equity);
                }
            }
        });
        if (!equity) {
            remove_parts({trades_path});
            return equity;
        }

        // Both whole: named only now, so that a run that fails, or is killed, midway leaves the
        // results before it as they were, rather than a part of a file, or the trades of one run
        // beside the curve of another.
        for (const auto& path: {trades_path, equity_path}) {
            std::filesystem::rename(part_of(path), path, failed);
            if (failed) {
                remove_parts({trades_path, equity_path});
                return std::unexpected(ResultsError{.errc = ResultsErrc::unwritable_file,
                                                    .detail = std::format("{}: renaming {} to it: {}", path.string(), part_of(path).string(), failed.message())});
            }
        }
        return {};
    }
}
