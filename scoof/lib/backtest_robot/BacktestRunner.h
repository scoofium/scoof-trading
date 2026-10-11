#pragma once

#include <expected>
#include <string>

#include "backtest_robot/BacktestOptions.h"
#include "instrument/Instruments.h"
#include "robot/Setup.h"

namespace scoof::robot {
    // The instrument `options` describe for `plan`, alone: a linear perpetual of the plan's id,
    // settled in the quote currency. Why not: precisions it cannot have, or a base currency the
    // symbol does not tell and --base does not give.
    [[nodiscard]]
    std::expected<Instruments, std::string> backtest_instruments(const TradingPlan& plan, const BacktestOptions& options);

    // Backtests the robot `options` describe over their files of trades, and prints what came
    // of it: a sim::Backtest whose Node is set up as robot/Setup.h says, just as the live robot's
    // is, with a simulated venue in place of the real one. Returns the process's exit code: 0,
    // 1 when a file could not be read through, 2 for what was asked wrong.
    [[nodiscard]]
    int run_backtest(const BacktestOptions& options);
}
