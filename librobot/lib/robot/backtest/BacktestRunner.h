#pragma once

#include <expected>
#include <memory>
#include <span>
#include <string_view>
#include <vector>

#include "engine/node/VenueError.h"
#include "model/bar/Bar.h"
#include "model/domain/InstrumentId.h"
#include "model/instrument/Instruments.h"
#include "model/tick/QuoteTick.h"
#include "model/tick/TradeTick.h"
#include "output/report/Reporter.h"
#include "robot/backtest/BacktestInputs.h"
#include "robot/backtest/BacktestOptions.h"
#include "robot/backtest/BacktestTypes.h"
#include "robot/backtest/BacktestVenue.h"
#include "robot/backtest/InstrumentsError.h"
#include "robot/setup/Setup.h"
#include "robot/setup/TradingPlan.h"
#include "robot/strategy/StrategyRegistry.h"
#include "sim/backtest/BacktestResult.h"
#include "sim/data/DataSource.h"
#include "sim/exchange/SimulatedExchangeConfig.h"

namespace scoof::robot {
    // `instrument` as `options` describe it, alone: a linear perpetual of that id, settled in
    // the quote currency. Why not: precisions it cannot have, or a base currency the symbol
    // does not tell and --base does not give.
    [[nodiscard]]
    std::expected<Instruments, InstrumentsError> backtest_instruments(const InstrumentId& instrument, const BacktestOptions& options);

    // The instruments `responses` hold, the bodies of a venue's instruments request saved
    // earlier, read by the one of `venues` that is `instrument`'s. Why not: a venue not among
    // them, responses that are not its instrument lists, or `instrument` not in them.
    [[nodiscard]]
    std::expected<Instruments, InstrumentsError> saved_instruments(const InstrumentId& instrument, std::span<const std::string_view> responses,
                                                                   std::span<const BacktestVenue> venues);

    // Runs `plan` over `data` in a sim::Backtest of `instruments`, whose Node is set up as
    // robot/setup/Setup.h says, just as the live robot's is, with a simulated venue of the
    // plan's first instrument's, of `terms`, in place of the real one; and gives what came of
    // it. The strategy says what it does to `reporter`. Why not: a plan of no instrument, one
    // that asks for the venue's bars, or a venue that cannot be attached, as for an instrument
    // that is not among `instruments`.
    [[nodiscard]]
    std::expected<sim::BacktestResult, VenueError> run_plan(const TradingPlan& plan, Instruments instruments, sim::SimulatedExchangeConfig terms,
                                                            std::vector<std::unique_ptr<BacktestData>> data, output::Reporter& reporter);

    // Says what came of a backtest of `plan` to `reporter`: what was replayed, the orders and
    // fills, the positions left, the round trips and what they came to, and each venue's
    // balances and equity; each round trip as a detail.
    void report(const sim::BacktestResult& result, const TradingPlan& plan, output::Reporter& reporter);

    // Backtests the robot `options` describe over their files of trades, laid out as `inputs`
    // say, with a strategy of `strategies`, and says what came of it to `reporter`; it prints
    // nothing itself. The files hold one instrument's trades, so the strategy must trade one.
    // That instrument is the venue's own, from its saved instruments request read by one of
    // the inputs' venues, if the options give one; else made of the options. Returns the
    // process's exit code: 0, 1 when a file could not be read through or the results not written, 2 for what was
    // asked wrong.
    [[nodiscard]]
    int run_backtest(const BacktestOptions& options, const BacktestInputs& inputs, output::Reporter& reporter, const StrategyRegistry& strategies);
}
