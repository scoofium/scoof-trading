#pragma once

#include <cstdint>

namespace scoof {
    enum class DataEngineError: std::uint8_t {
        NoClient,         ///< nothing to route the command or request to
        DuplicateClient,  ///< a client with this id is already registered
        NotSubscribed,    ///< unsubscribe without a matching subscribe on the routed client
        InvalidState,     ///< the lifecycle transition is not allowed from the current state
    };
}
