#pragma once

#include <utility>

#include "common/FeedDataClient.h"
#include "okx/ContractSizes.h"
#include "okx/MarketFeed.h"
#include "okx/Symbology.h"

namespace scoof::adapter::okx {
    // The engine's client of OKX's market data, its id and venue "OKX"; see FeedDataClient.
    template<scoof::MarketData... Ts>
    class OkxDataClient final: public FeedDataClient<MarketFeed, Ts...> {
    public:
        // The registries, which the instrument lists go into, must outlive it.
        OkxDataClient(const io::IOContext& context, RestFetch fetch, Instruments& instruments, Currencies& currencies, ContractSizes& contract_sizes,
                      MarketFeedConfig config = {}):
            FeedDataClient<MarketFeed, Ts...>(VENUE, context, std::move(fetch), instruments, currencies, contract_sizes, std::move(config)) {}
    };
}
