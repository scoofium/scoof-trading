#pragma once

#include <utility>

#include "adapter/bybit/feed/MarketFeed.h"
#include "adapter/bybit/instrument/Symbology.h"
#include "live/data/FeedDataClient.h"

namespace scoof::live::bybit {
    // The engine's client of Bybit's market data, its id and venue "BYBIT"; see FeedDataClient.
    template<scoof::MarketData... Ts>
    class BybitDataClient final: public FeedDataClient<adapter::bybit::MarketFeed, Ts...> {
    public:
        // `instruments` and `currencies`, which the instrument lists go into, must outlive it.
        BybitDataClient(const io::IOContext& context, adapter::RestFetch fetch, Instruments& instruments, Currencies& currencies, adapter::bybit::MarketFeedConfig config = {}):
            FeedDataClient<adapter::bybit::MarketFeed, Ts...>(adapter::bybit::VENUE, context, std::move(fetch), instruments, currencies, std::move(config)) {}
    };
}
