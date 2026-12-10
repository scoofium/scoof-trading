#pragma once

#include <functional>
#include <memory>

#include "output/report/Reporter.h"
#include "robot/Robot.h"
#include "robot/setup/RobotRun.h"

namespace scoof::robot {
    // Something a program adds to the robot's node besides the venue's clients and the
    // strategy, such as a publisher for a dashboard: made once the node is set up, before it
    // starts, and destroyed before the node is. It knows the node; the robot knows nothing of
    // it but that it is kept, so that a program links what an addon needs only if it has one.
    // Of the node's thread, which it is made and destroyed on.
    class RobotAddon {
    public:
        virtual ~RobotAddon() = default;
    };

    // Makes a program's addon for `node`, of the run `run`; null, having told `reporter` why,
    // when it cannot, and the robot does not run then. All three outlive the addon.
    using RobotAddonFactory = std::function<std::unique_ptr<RobotAddon>(Node& node, const RobotRun& run, output::Reporter& reporter)>;
}
