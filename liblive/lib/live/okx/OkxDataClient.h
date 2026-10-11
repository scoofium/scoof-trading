#pragma once

#include <utility>

#include "adapter/okx/feed/MarketFeed.h"
#include "adapter/okx/instrument/ContractSizes.h"
#include "adapter/okx/instrument/Symbology.h"
#include "live/data/FeedDataClient.h"

namespace scoof::live::okx {
    // The engine's client of OKX's market data, its id and venue "OKX"; see FeedDataClient.
    template<scoof::MarketData... Ts>
    class OkxDataClient final: public FeedDataClient<adapter::okx::MarketFeed, Ts...> {
    public:
        // The registries, which the instrument lists go into, must outlive it.
        OkxDataClient(const io::IOContext& context, adapter::RestFetch fetch, Instruments& instruments, Currencies& currencies, adapter::okx::ContractSizes& contract_sizes,
                      adapter::okx::MarketFeedConfig config = {}):
            FeedDataClient<adapter::okx::MarketFeed, Ts...>(adapter::okx::VENUE, context, std::move(fetch), instruments, currencies, contract_sizes, std::move(config)) {}
    };
}
