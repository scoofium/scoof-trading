#pragma once

#include "model/domain/Price.h"
#include "model/position/PositionSide.h"
#include "model/tick/QuoteTick.h"

namespace scoof {
    // The price a position of `side` would close at now, taking the book's other side: a long
    // sells to the bid, a short buys from the ask. A flat one has nothing to close, and is given
    // the bid. What values open positions at the market, so that the robot's dashboard and a
    // backtest's equity mark them alike. `P` is a price or an optional one, for a book whose
    // sides may be unknown.
    template<typename P>
    [[nodiscard]]
    constexpr P closing_price(const PositionSide side, const P& bid, const P& ask) noexcept {
        return side == PositionSide::Short ? ask : bid;
    }

    // Of a quote.
    [[nodiscard]]
    constexpr Price<> closing_price(const PositionSide side, const QuoteTick& quote) noexcept {
        return closing_price(side, quote.bid(), quote.ask());
    }
}
