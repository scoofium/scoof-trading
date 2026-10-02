#pragma once

#include <optional>
#include <variant>

#include "DataType.h"
#include "str/CString.h"

namespace scoof {
    /// Asks the routed client to stream `type` for `key`; reference counted per client.
    template<MarketData... Ts>
    struct SubscribeData {
        DataType<Ts...> type;
        CString<> key; // copied into the subscription without allocating
        std::optional<CString<>> client_id{};
        std::optional<CString<>> venue{};
    };

    /// Releases one SubscribeData of the routed client for (`type`, `key`).
    template<MarketData... Ts>
    struct UnsubscribeData {
        DataType<Ts...> type;
        CString<> key;
        std::optional<CString<>> client_id{};
        std::optional<CString<>> venue{};
    };

    template<MarketData... Ts>
    using DataCommand = std::variant<SubscribeData<Ts...>, UnsubscribeData<Ts...>>;
}
