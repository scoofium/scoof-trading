#pragma once

#include <string>

#include "scoof/backtest_robot/InstrumentsErrc.h"

namespace scoof::robot {
    // Why a backtest has no instrument to trade.
    struct InstrumentsError final {
        InstrumentsErrc errc = InstrumentsErrc::invalid_instrument;
        std::string detail; // for the user: what could not be used, and why
    };
}
