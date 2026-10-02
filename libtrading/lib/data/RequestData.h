#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>

#include "DataType.h"

namespace scoof {
    using DataRequestId = std::uint64_t;

    /// Historical data request, answered through the handler given to DataEngine::request().
    template<MarketData... Ts>
    struct RequestData {
        DataType<Ts...> type;
        std::string key;
        std::optional<std::chrono::milliseconds> start{};
        std::optional<std::chrono::milliseconds> end{};
        std::optional<std::size_t> limit{};
        std::optional<std::string> client_id{};
        std::optional<std::string> venue{};
    };
}
