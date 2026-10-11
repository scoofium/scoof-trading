#pragma once

#include <expected>
#include <span>
#include <string_view>

#include "backtest_robot/BacktestOptions.h"
#include "backtest_robot/BacktestVenue.h"
#include "backtest_robot/InstrumentsError.h"
#include "instrument/Instruments.h"
#include "robot/Setup.h"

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

    // Backtests the robot `options` describe over their files of trades, and prints what came
    // of it: a sim::Backtest whose Node is set up as robot/Setup.h says, just as the live robot's
    // is, with a simulated venue in place of the real one. The instrument is the venue's own,
    // from its saved instruments request read by one of `venues`, if the options give one; else
    // made of the options. Returns the process's exit code: 0, 1 when a file could not be read
    // through, 2 for what was asked wrong.
    [[nodiscard]]
    int run_backtest(const BacktestOptions& options, std::span<const BacktestVenue> venues = {});
}
