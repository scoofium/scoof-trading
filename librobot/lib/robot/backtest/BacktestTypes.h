#pragma once

#include "robot/Robot.h"
#include "sim/backtest/Backtest.h"
#include "sim/backtest/SimVenue.h"
#include "sim/data/DataSource.h"
#include "sim/data/VectorSource.h"

namespace scoof::robot {
    // libsim's, of the robot's market data (RobotTypes).
    using Backtest = RobotTypes::apply<sim::Backtest>;
    using SimVenue = RobotTypes::apply<sim::SimVenue>;

    // The market data a backtest of the robot replays, and such data held in memory.
    using BacktestData = RobotTypes::apply<sim::DataSource>;
    using BacktestItems = RobotTypes::apply<sim::VectorSource>;
}
