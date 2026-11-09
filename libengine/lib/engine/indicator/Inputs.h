#pragma once

#include "engine/indicator/FlowEvent.h"
#include "engine/indicator/Indicator.h"
#include "model/bar/Bar.h"
#include "model/domain/Price.h"
#include "model/tick/QuoteTick.h"
#include "model/tick/TradeTick.h"
#include "tools/decimal/FixedDouble.h"

// What indicators read of the model's data: projections from a bar, quote or trade to an
// indicator's Input, for IndicatorBinding and chain(). Those of doubles suit the averaging
// indicators; those of prices, which stay exact, Highest and Lowest; flow() the order flow
// indicators, which take trades and quotes alike.
namespace scoof::indicator::input {
    [[nodiscard]]
    inline double close(const Bar& bar) noexcept {
        return to_double(bar.close());
    }

    [[nodiscard]]
    inline double open(const Bar& bar) noexcept {
        return to_double(bar.open());
    }

    [[nodiscard]]
    inline double high(const Bar& bar) noexcept {
        return to_double(bar.high());
    }

    [[nodiscard]]
    inline double low(const Bar& bar) noexcept {
        return to_double(bar.low());
    }

    [[nodiscard]]
    inline double volume(const Bar& bar) noexcept {
        return to_double(bar.volume());
    }

    // (high + low + close) / 3.
    [[nodiscard]]
    inline double typical(const Bar& bar) noexcept {
        return (high(bar) + low(bar) + close(bar)) / 3.0;
    }

    [[nodiscard]]
    inline Price<> close_price(const Bar& bar) noexcept {
        return bar.close();
    }

    [[nodiscard]]
    inline Price<> high_price(const Bar& bar) noexcept {
        return bar.high();
    }

    [[nodiscard]]
    inline Price<> low_price(const Bar& bar) noexcept {
        return bar.low();
    }

    // Halfway between the bid and the ask.
    [[nodiscard]]
    inline double mid(const QuoteTick& quote) noexcept {
        return (to_double(quote.bid()) + to_double(quote.ask())) / 2.0;
    }

    // The ask less the bid.
    [[nodiscard]]
    inline double spread(const QuoteTick& quote) noexcept {
        return to_double(quote.ask()) - to_double(quote.bid());
    }

    [[nodiscard]]
    inline double price(const TradeTick& trade) noexcept {
        return to_double(trade.price());
    }

    // A trade, as an order flow indicator takes it.
    [[nodiscard]]
    inline FlowEvent flow(const TradeTick& trade) noexcept {
        return FlowEvent::trade(trade.price(), to_double(trade.size()), trade.aggressor(), trade.ts_venue());
    }

    // The top of the book a quote tells, as an order flow indicator takes it.
    [[nodiscard]]
    inline FlowEvent flow(const QuoteTick& quote) noexcept {
        return FlowEvent::quote(quote.bid(), to_double(quote.bid_size()), quote.ask(), to_double(quote.ask_size()), quote.ts_venue());
    }
}
