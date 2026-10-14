#pragma once

#include <memory>
#include <string_view>

#include "live/node/LiveNode.h"
#include "live/venue/Venue.h"
#include "live/venue/VenueCredentials.h"
#include "model/bar/Bar.h"
#include "model/book/OrderBookDeltas.h"
#include "model/funding/FundingRate.h"
#include "model/tick/QuoteTick.h"
#include "model/tick/TradeTick.h"

namespace scoof::robot {
    // liblive's, of the robot's market data; see robot/Robot.h for the list. What runs the
    // robot's Node live, and a real venue it can trade on, with what it is traded
    // on with; see live/node/LiveNode.h and live/venue/Venue.h.
    using LiveNode = live::LiveNode<QuoteTick, TradeTick, Bar, OrderBookDeltas, FundingRate>;
    using LiveVenue = live::Venue<QuoteTick, TradeTick, Bar, OrderBookDeltas, FundingRate>;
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
