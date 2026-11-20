#pragma once

#include <span>
#include <string>

#include "adapter/common/feed/FeedData.h"
#include "collector/MarketTap.h"
#include "quest/sink/QuestSink.h"

namespace scoof::collector {
    // Writes the market data a recording records to QuestDB too, through a QuestSink, whose
    // tables of `data` it makes: trades, quotes, each instrument's book after every update,
    // funding rates and liquidations, a table each, named as the robot's are, so that the two
    // share a server, each table of its own prefix.
    //
    // On the feed's loop's thread, which must be the sink's home; the sink must outlive it.
    class QuestTap final: public MarketTap {
    public:
        QuestTap(quest::QuestSink& sink, std::span<const adapter::FeedData> data);

        void take(const TradeTick& trade) override;
        void take(const QuoteTick& quote) override;
        void take(const OrderBookDeltas& book) override;
        void take(const FundingRate& funding) override;
        void take(const Liquidation& liquidation) override;

    private:
        quest::QuestSink& _sink;
        std::string _trades;
        std::string _quotes;
        std::string _books;
        std::string _funding;
        std::string _liquidations;
    };
}
