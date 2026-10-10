#pragma once

#include "io/IOContext.h"
#include "robot/RobotOptions.h"
#include "robot/RobotVenue.h"

namespace scoof::robot {
    // Runs the robot `options` describe on `venue`, until SIGINT or SIGTERM, or --seconds: a
    // Node with the venue's clients, risk limits of the strategy's size, and an EmaCross. On
    // stopping, the strategy cancels its orders and closes its position, and the loop runs a
    // few seconds more for those requests to go out. The API key is read from the environment
    // variables the venue names. Returns the process's exit code: 0, 1 when something failed,
    // 2 for what was asked wrong.
    //
    // `venue`'s clients run on `context`; the venue must not have been attached yet.
    [[nodiscard]]
    int run_robot(const io::IOContext& context, const RobotVenue& venue, const RobotOptions& options);
}
