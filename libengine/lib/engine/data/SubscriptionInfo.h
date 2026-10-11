#pragma once

#include <cstddef>

#include "engine/data/DataType.h"
#include "tools/str/CString.h"

namespace scoof {
    // One active subscription of a client, as reported by DataEngine::subscriptions().
    template<MarketData... Ts>
    struct SubscriptionInfo {
        CString<> client_id;
        DataType<Ts...> type;
        CString<> key;
        std::size_t count;

        friend bool operator==(const SubscriptionInfo&, const SubscriptionInfo&) = default;
    };
}
