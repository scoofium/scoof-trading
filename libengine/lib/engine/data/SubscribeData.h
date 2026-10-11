#pragma once

#include <optional>

#include "engine/data/DataType.h"
#include "tools/str/CString.h"

namespace scoof {
    // Asks the routed client to stream `type` for `key`; reference counted per client.
    template<MarketData... Ts>
    struct SubscribeData {
        DataType<Ts...> type;
        CString<> key; // copied into the subscription without allocating
        std::optional<CString<>> client_id{};
        std::optional<CString<>> venue{};
    };
}
