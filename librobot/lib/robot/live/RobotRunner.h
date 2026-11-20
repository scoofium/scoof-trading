#pragma once

#include "connect/io/IOContext.h"
#include "output/report/Reporter.h"
#include "robot/live/RobotOptions.h"
#include "robot/live/RobotVenue.h"
#include "robot/setup/RobotAddon.h"
#include "robot/strategy/StrategyRegistry.h"

namespace scoof::robot {
    // Runs the robot `options` describe on `venue`, until SIGINT or SIGTERM, or --seconds: a
    // Node on the event loop, set up as robot/setup/Setup.h says, with the venue's clients, risk
    // the plan's risk limits, and the strategy asked for, of `strategies`: the same as a
    // backtest of the options. On stopping, the strategy cancels its orders and closes its
    // position, and the loop runs a few seconds more for those requests to go out. The API key
    // is read from the environment variables the venue names. What it does, and what goes
    // wrong, is said to `reporter`; it prints nothing itself. Returns the process's exit code:
    // 0, 1 when something failed, as the venue refusing the API key, 2 for what was asked wrong.
    //
    // `venue`'s clients run on `context`; the venue must not have been attached yet. `addon`,
    // if given, is made once the node is set up, and kept until the node stops; when it makes
    // none, the robot does not run, and 1 is returned.
    [[nodiscard]]
    int run_robot(const io::IOContext& context, const RobotVenue& venue, const RobotOptions& options, output::Reporter& reporter, const StrategyRegistry& strategies,
                  const RobotAddonFactory& addon = {});
}
