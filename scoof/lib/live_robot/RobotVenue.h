#pragma once

#include <memory>
#include <string_view>

#include "QuoteTick.h"
#include "TradeTick.h"
#include "bar/Bar.h"
#include "live/LiveNode.h"
#include "live/Venue.h"
#include "live/VenueCredentials.h"

namespace scoof::robot {
    // What runs the robot's Node live, and a real venue it can trade on, with what it is traded
    // on with; see live/LiveNode.h and live/Venue.h.
    using LiveNode = live::LiveNode<QuoteTick, TradeTick, Bar>;
    using LiveVenue = live::Venue<QuoteTick, TradeTick, Bar>;
    using live::Environment;
    using live::VenueCredentials;
    using live::VenueEvents;
    using live::VenueKeyVariables;
    using live::VenueSettings;

    // A venue as the robot offers it: the venue, which connects the Node to it, and what only
    // the robot's command line makes of it.
    struct RobotVenue final {
        std::string_view name;               // for --venue, e.g. "bybit"
        std::string_view default_instrument; // traded unless another is given: an engine instrument id of the venue
        std::unique_ptr<LiveVenue> venue;
    };
}
