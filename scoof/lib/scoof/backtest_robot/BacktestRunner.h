#pragma once

#include <expected>
#include <memory>
#include <span>
#include <string_view>
#include <vector>

#include "engine/node/VenueError.h"
#include "model/bar/Bar.h"
#include "model/instrument/Instruments.h"
#include "model/tick/QuoteTick.h"
#include "model/tick/TradeTick.h"
#include "scoof/backtest_robot/BacktestOptions.h"
#include "scoof/backtest_robot/BacktestVenue.h"
#include "scoof/backtest_robot/InstrumentsError.h"
#include "scoof/report/Reporter.h"
#include "scoof/robot/Setup.h"
#include "scoof/robot/TradingPlan.h"
#include "scoof/strategy/BuiltinStrategies.h"
#include "scoof/strategy/StrategyRegistry.h"
#include "sim/backtest/BacktestResult.h"
#include "sim/data/DataSource.h"
#include "sim/exchange/SimulatedExchangeConfig.h"

namespace scoof::robot {
    // The instrument `options` describe for `plan`, alone: a linear perpetual of the plan's id,
    // settled in the quote currency. Why not: precisions it cannot have, or a base currency the
    // symbol does not tell and --base does not give.
    [[nodiscard]]
    std::expected<Instruments, InstrumentsError> backtest_instruments(const TradingPlan& plan, const BacktestOptions& options);

    // The instruments `responses` hold, the bodies of a venue's instruments request saved
    // earlier, read by the one of `venues` that is the plan's instrument's. Why not: a venue
    // not among them, responses that are not its instrument lists, or the plan's instrument not
    // in them.
    [[nodiscard]]
    std::expected<Instruments, InstrumentsError> saved_instruments(const TradingPlan& plan, std::span<const std::string_view> responses,
                                                                   std::span<const BacktestVenue> venues);

    // The market data a backtest of the robot replays.
    using BacktestData = sim::DataSource<QuoteTick, TradeTick, Bar>;

    // Runs `plan` over `data` in a sim::Backtest of `instruments`, whose Node is set up as
    // scoof/robot/Setup.h says, just as the live robot's is, with a simulated venue of the
    // plan's instrument's, of `terms`, in place of the real one; and gives what came of it. The
    // strategy says what it does to `reporter`. Why not, if the venue cannot be attached: an
    // instrument that is not among `instruments`.
    [[nodiscard]]
    std::expected<sim::BacktestResult, VenueError> run_plan(const TradingPlan& plan, Instruments instruments, sim::SimulatedExchangeConfig terms,
                                                            std::vector<std::unique_ptr<BacktestData>> data, Reporter& reporter);

    // Says what came of a backtest of `plan` to `reporter`: what was replayed, the orders and
    // fills, the positions left, and each venue's balances.
    void report(const sim::BacktestResult& result, const TradingPlan& plan, Reporter& reporter);

    // Backtests the robot `options` describe over their files of trades, with a strategy of
    // `strategies`, and says what came of it to `reporter`; it prints nothing itself. The
    // instrument is the venue's own, from its saved instruments request read by one of
    // `venues`, if the options give one; else made of the options. Returns the process's exit
    // code: 0, 1 when a file could not be read through, 2 for what was asked wrong.
    [[nodiscard]]
    int run_backtest(const BacktestOptions& options, std::span<const BacktestVenue> venues, Reporter& reporter,
                     const StrategyRegistry& strategies = builtin_strategies());
}
