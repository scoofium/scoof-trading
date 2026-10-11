#pragma once

#include "bar/Bar.h"
#include "node/Node.h"
#include "node/Venue.h"
#include "strategy/Strategy.h"
#include "strategy/StrategyContext.h"
#include "tick/QuoteTick.h"
#include "tick/TradeTick.h"

namespace scoof::robot {
    // The market data the robot's strategies take: quotes, which the risk engine values orders
    // by, trades, and bars. The same types live and in a backtest: both run a Node of them.
    using Node = scoof::Node<QuoteTick, TradeTick, Bar>;
    using RobotStrategy = Strategy<QuoteTick, TradeTick, Bar>;
    using RobotContext = StrategyContext<QuoteTick, TradeTick, Bar>;

    // A venue the robot's Node can trade on, real or simulated; see node/Venue.h.
    using Venue = scoof::Venue<QuoteTick, TradeTick, Bar>;
}
