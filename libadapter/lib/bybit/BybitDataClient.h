#pragma once

#include <utility>

#include "bybit/MarketFeed.h"
#include "bybit/Symbology.h"
#include "common/FeedDataClient.h"

namespace scoof::adapter::bybit {
    // The engine's client of Bybit's market data, its id and venue "BYBIT"; see FeedDataClient.
    template<scoof::MarketData... Ts>
    class BybitDataClient final: public FeedDataClient<MarketFeed, Ts...> {
    public:
        // `instruments` and `currencies`, which the instrument lists go into, must outlive it.
        BybitDataClient(const io::IOContext& context, RestFetch fetch, Instruments& instruments, Currencies& currencies, MarketFeedConfig config = {}):
            FeedDataClient<MarketFeed, Ts...>(VENUE, context, std::move(fetch), instruments, currencies, std::move(config)) {}
    };
}
