#pragma once

#include <span>
#include <vector>

#include "model/instrument/Instruments.h"
#include "model/order/event/OrderFilled.h"
#include "sim/backtest/RoundTrip.h"

namespace scoof::sim {
    // The round trips `fills` made, in the order they opened: each instrument's fills, in
    // order, taken as one account's in one-way mode, as a SimulatedExchange keeps it. A fill
    // that reverses a position ends one trip and begins the next, its commission shared between
    // them by size. A position left open at the end is a trip marked open.
    //
    // Commissions are counted in the currency the profit is in, as a simulated venue charges
    // them, but for a pair's buy, charged in the base currency it bought: that is valued at the
    // fill's price. Fills of instruments not in `instruments`, or that a position refuses, are
    // left out.
    [[nodiscard]]
    std::vector<RoundTrip> round_trips(std::span<const OrderFilled> fills, const Instruments& instruments);
}
