#pragma once

#include <span>
#include <string>

#include "adapter/common/feed/FeedData.h"
#include "collector/MarketTap.h"
#include "tsdb/sink/TsdbSink.h"

namespace scoof::collector {
    // Writes the market data a recording records to a time-series database too, through a TsdbSink,
    // whose tables of `data` it makes: trades, quotes, each instrument's book after every update,
    // funding rates and liquidations, a table each, named as the robot's are, so that the two share
    // a server, each table of its own prefix.
    //
    // On the feed's loop's thread, which must be the sink's home; the sink must outlive it.
    class TsdbTap final: public MarketTap {
    public:
        TsdbTap(tsdb::TsdbSink& sink, std::span<const adapter::FeedData> data);

        void take(const TradeTick& trade) override;
        void take(const QuoteTick& quote) override;
        void take(const OrderBookDeltas& book) override;
        void take(const FundingRate& funding) override;
        void take(const Liquidation& liquidation) override;

    private:
        tsdb::TsdbSink& _sink;
        std::string _trades;
        std::string _quotes;
        std::string _books;
        std::string _funding;
        std::string _liquidations;
    };
}
