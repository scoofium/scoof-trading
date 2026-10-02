#pragma once

#include <optional>
#include <string>
#include <variant>

#include "DataType.h"

namespace scoof {
    /// Asks the routed client to stream `type` for `key`; reference counted per client.
    template<MarketData... Ts>
    struct SubscribeData {
        DataType<Ts...> type;
        std::string key;
        std::optional<std::string> client_id{};
        std::optional<std::string> venue{};
    };

    /// Releases one SubscribeData of the routed client for (`type`, `key`).
    template<MarketData... Ts>
    struct UnsubscribeData {
        DataType<Ts...> type;
        std::string key;
        std::optional<std::string> client_id{};
        std::optional<std::string> venue{};
    };

    template<MarketData... Ts>
    using DataCommand = std::variant<SubscribeData<Ts...>, UnsubscribeData<Ts...>>;
}
