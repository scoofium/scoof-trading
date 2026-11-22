#pragma once

#include "model/book/OrderBookDeltas.h"
#include "model/funding/FundingRate.h"
#include "model/liquidation/Liquidation.h"
#include "model/tick/QuoteTick.h"
#include "model/tick/TradeTick.h"

namespace scoof::collector {
    // What else takes the market data a recording records, as it comes: handed each item the feed
    // gives, after the collector, as the time-series database's writer is
    // (collector/tsdb/TsdbTap.h).
    //
    // On the feed's loop's thread.
    class MarketTap {
    public:
        virtual ~MarketTap() = default;

        virtual void take(const TradeTick& trade) = 0;
        virtual void take(const QuoteTick& quote) = 0;
        virtual void take(const OrderBookDeltas& book) = 0;
        virtual void take(const FundingRate& funding) = 0;
        virtual void take(const Liquidation& liquidation) = 0;
    };
}
