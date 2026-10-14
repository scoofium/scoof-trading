#pragma once

#include "model/bar/Bar.h"
#include "model/book/OrderBookDeltas.h"
#include "model/funding/FundingRate.h"
#include "model/tick/QuoteTick.h"
#include "model/tick/TradeTick.h"
#include "sim/backtest/Backtest.h"
#include "sim/backtest/SimVenue.h"
#include "sim/data/DataSource.h"
#include "sim/data/VectorSource.h"

namespace scoof::robot {
    // libsim's, of the robot's market data; see robot/Robot.h for the list.
    using Backtest = sim::Backtest<QuoteTick, TradeTick, Bar, OrderBookDeltas, FundingRate>;
    using SimVenue = sim::SimVenue<QuoteTick, TradeTick, Bar, OrderBookDeltas, FundingRate>;

    // The market data a backtest of the robot replays, and such data held in memory.
    using BacktestData = sim::DataSource<QuoteTick, TradeTick, Bar, OrderBookDeltas, FundingRate>;
    using BacktestItems = sim::VectorSource<QuoteTick, TradeTick, Bar, OrderBookDeltas, FundingRate>;
}
