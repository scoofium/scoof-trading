#pragma once

#include <functional>
#include <span>
#include <string_view>

#include "model/instrument/InstrumentSpec.h"
#include "robot/backtest/BacktestVenue.h"
#include "store/columns/BookColumns.h"
#include "store/columns/FundingColumns.h"
#include "store/columns/TradeColumns.h"

namespace scoof::robot {
    // What a program gives a backtest that is the program's to know, not the robot's: what it
    // backtests by default, how its files of trades, order books and funding rates are laid out,
    // and the venues whose saved instruments it can read.
    struct BacktestInputs final {
        // The instrument a strategy trades unless it is asked for another; empty for none.
        std::string_view default_instrument{};
        // The columns of a file of trades of the instrument of `spec`: every row is its, and
        // prices and sizes are read at its precisions.
        std::function<store::TradeColumns(const InstrumentSpec& spec)> trade_columns{};
        // The same, of a file of its order book's updates; none if the program reads no books.
        std::function<store::BookColumns(const InstrumentSpec& spec)> book_columns{};
        // The same, of a file of its funding rates; none if the program reads no funding.
        std::function<store::FundingColumns(const InstrumentSpec& spec)> funding_columns{};
        std::span<const BacktestVenue> venues{};
    };
}
