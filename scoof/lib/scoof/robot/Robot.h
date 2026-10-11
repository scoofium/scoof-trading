#pragma once

#include "engine/node/Node.h"
#include "engine/node/Venue.h"
#include "engine/strategy/Strategy.h"
#include "engine/strategy/StrategyContext.h"
#include "model/bar/Bar.h"
#include "model/tick/QuoteTick.h"
#include "model/tick/TradeTick.h"

namespace scoof::robot {
    // The market data the robot's strategies take: quotes, which the risk engine values orders
    // by, trades, and bars. The same types live and in a backtest: both run a Node of them.
    using Node = scoof::Node<QuoteTick, TradeTick, Bar>;
    using RobotStrategy = Strategy<QuoteTick, TradeTick, Bar>;
    using RobotContext = StrategyContext<QuoteTick, TradeTick, Bar>;

    // A venue the robot's Node can trade on, real or simulated; see engine/node/Venue.h.
    using Venue = scoof::Venue<QuoteTick, TradeTick, Bar>;
}
