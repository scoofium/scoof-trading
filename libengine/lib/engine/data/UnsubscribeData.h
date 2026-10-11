#pragma once

#include <optional>

#include "engine/data/DataType.h"
#include "tools/str/CString.h"

namespace scoof {
    // Releases one SubscribeData of the routed client for (`type`, `key`).
    template<MarketData... Ts>
    struct UnsubscribeData {
        DataType<Ts...> type;
        CString<> key;
        std::optional<CString<>> client_id{};
        std::optional<CString<>> venue{};
    };
}
