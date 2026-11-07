#pragma once

#include <variant>

#include "engine/node/Node.h"
#include "engine/node/Venue.h"
#include "engine/strategy/Strategy.h"
#include "engine/strategy/StrategyContext.h"
#include "model/bar/Bar.h"
#include "model/book/OrderBookDeltas.h"
#include "model/funding/FundingRate.h"
#include "model/liquidation/Liquidation.h"
#include "model/tick/QuoteTick.h"
#include "model/tick/TradeTick.h"
#include "tools/TypePack.h"

namespace scoof::robot {
    // The market data the robot's strategies take: quotes, which the risk engine values orders
    // by, trades, bars, order book updates, funding rates, which a simulated venue charges its
    // positions, and the liquidations venues push of contracts. The same types live and in a
    // backtest: both run a Node of them. Live, a venue whose feed gives no funding rates, or no
    // liquidations of an instrument, leaves their subscriptions unanswered.
    //
    // Written here alone: every template of the robot's types, of this library, liblive's,
    // libsim's or a program's venues, is made of this list with RobotTypes::apply.
    using RobotTypes = TypeList<QuoteTick, TradeTick, Bar, OrderBookDeltas, FundingRate, Liquidation>;

    using Node = RobotTypes::apply<scoof::Node>;
    using RobotStrategy = RobotTypes::apply<Strategy>;
    using RobotContext = RobotTypes::apply<StrategyContext>;

    // An item of that data.
    using RobotData = RobotTypes::apply<std::variant>;

    // A venue the robot's Node can trade on, real or simulated; see engine/node/Venue.h.
    using Venue = RobotTypes::apply<scoof::Venue>;
}
