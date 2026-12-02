#pragma once

#include <utility>

#include "adapter/binance/feed/MarketFeed.h"
#include "adapter/binance/instrument/Symbology.h"
#include "live/data/FeedDataClient.h"

namespace scoof::live::binance {
    // The engine's client of Binance's USDⓈ-M market data, its id and venue "BINANCE"; see
    // FeedDataClient.
    template<scoof::MarketData... Ts>
    class BinanceDataClient final: public FeedDataClient<adapter::binance::MarketFeed, Ts...> {
    public:
        // `instruments` and `currencies`, which the instrument list goes into, must outlive it.
        BinanceDataClient(const io::IOContext& context, adapter::RestFetch fetch, Instruments& instruments, Currencies& currencies,
                          adapter::binance::MarketFeedConfig config = {}):
            FeedDataClient<adapter::binance::MarketFeed, Ts...>(adapter::binance::VENUE, context, std::move(fetch), instruments, currencies, std::move(config)) {}
    };
}
