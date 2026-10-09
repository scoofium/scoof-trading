#pragma once

#include "QuoteTick.h"
#include "TradeTick.h"
#include "bar/Bar.h"
#include "common/LiveNode.h"
#include "strategy/Strategy.h"
#include "strategy/StrategyContext.h"

namespace scoof::robot {
    // The market data the robot's strategies take: quotes, which the risk engine values orders
    // by, trades, and bars. The same types live, on a Node, and in a sim::Backtest of them.
    using Node = adapter::LiveNode<QuoteTick, TradeTick, Bar>;
    using RobotStrategy = Strategy<QuoteTick, TradeTick, Bar>;
    using RobotContext = StrategyContext<QuoteTick, TradeTick, Bar>;
}
