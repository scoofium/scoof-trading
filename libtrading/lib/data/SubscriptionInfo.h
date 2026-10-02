#pragma once

#include <cstddef>
#include <string>

#include "DataType.h"

namespace scoof {
    /// One active subscription of a client, as reported by DataEngine::subscriptions().
    template<MarketData... Ts>
    struct SubscriptionInfo {
        std::string client_id;
        DataType<Ts...> type;
        std::string key;
        std::size_t count;

        friend bool operator==(const SubscriptionInfo&, const SubscriptionInfo&) = default;
    };
}
