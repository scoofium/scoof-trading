#pragma once

#include <variant>

#include "engine/node/Node.h"
#include "engine/node/Venue.h"
#include "engine/strategy/Strategy.h"
#include "engine/strategy/StrategyContext.h"
#include "model/bar/Bar.h"
#include "model/book/OrderBookDeltas.h"
#include "model/funding/FundingRate.h"
#include "model/tick/QuoteTick.h"
#include "model/tick/TradeTick.h"

namespace scoof::robot {
    // The market data the robot's strategies take: quotes, which the risk engine values orders
    // by, trades, bars, order book updates, and funding rates, which a simulated venue charges
    // its positions. The same types live and in a backtest: both run a Node of them. Live, a
    // venue whose feed gives no funding rates leaves their subscriptions unanswered.
    //
    // The list is spelled out again where another library's templates are named for the robot
    // (robot/live/RobotVenue.h, robot/backtest/BacktestTypes.h, and a program's venues): a
    // list that differs from this one does not compile where the two meet.
    using Node = scoof::Node<QuoteTick, TradeTick, Bar, OrderBookDeltas, FundingRate>;
    using RobotStrategy = Strategy<QuoteTick, TradeTick, Bar, OrderBookDeltas, FundingRate>;
    using RobotContext = StrategyContext<QuoteTick, TradeTick, Bar, OrderBookDeltas, FundingRate>;

    // An item of that data.
    using RobotData = std::variant<QuoteTick, TradeTick, Bar, OrderBookDeltas, FundingRate>;

    // A venue the robot's Node can trade on, real or simulated; see engine/node/Venue.h.
    using Venue = scoof::Venue<QuoteTick, TradeTick, Bar, OrderBookDeltas, FundingRate>;
}
