#pragma once

#include "QuoteTick.h"
#include "TradeTick.h"
#include "bar/Bar.h"
#include "live/LiveNode.h"
#include "live/Venue.h"
#include "strategy/Strategy.h"
#include "strategy/StrategyContext.h"

namespace scoof::robot {
    // The market data the robot's strategies take: quotes, which the risk engine values orders
    // by, trades, and bars. The same types live, on a Node, and in a sim::Backtest of them.
    using Node = live::LiveNode<QuoteTick, TradeTick, Bar>;
    using RobotStrategy = Strategy<QuoteTick, TradeTick, Bar>;
    using RobotContext = StrategyContext<QuoteTick, TradeTick, Bar>;

    // A real venue the robot's Node can trade on, and what it is traded on with; see live/Venue.h.
    using Venue = live::Venue<QuoteTick, TradeTick, Bar>;
    using live::Environment;
    using live::VenueCredentials;
    using live::VenueEvents;
    using live::VenueKeyVariables;
    using live::VenueSettings;
}
