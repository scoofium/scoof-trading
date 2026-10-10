#pragma once

#include <memory>
#include <string_view>

#include "robot/Robot.h"

namespace scoof::robot {
    // A venue as the robot offers it: the venue, which connects the Node to it, and what only
    // the robot's command line makes of it.
    struct RobotVenue final {
        std::string_view name;               // for --venue, e.g. "bybit"
        std::string_view default_instrument; // traded unless another is given: an engine instrument id of the venue
        std::unique_ptr<Venue> venue;
    };
}
