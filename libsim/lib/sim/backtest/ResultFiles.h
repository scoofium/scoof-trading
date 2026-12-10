#pragma once

#include <expected>
#include <filesystem>

#include "sim/backtest/BacktestResult.h"
#include "sim/backtest/ResultsError.h"

namespace scoof::sim {
    // Writes what a backtest came to into `directory`, made if it is not there, as CSV files
    // for a spreadsheet or a plot: trades.csv, a round trip a row, and equity.csv, a point of
    // a venue's equity curve a row. Times are milliseconds since the epoch, and in UTC as
    // text; amounts are exact, as the backtest has them. Files there already are replaced, but
    // only once both are written whole, each as its .part first: a failure or a crash midway
    // leaves the results before as they were. Why not, if the directory or a file cannot be
    // written.
    [[nodiscard]]
    std::expected<void, ResultsError> write_results(const std::filesystem::path& directory, const BacktestResult& result);
}
