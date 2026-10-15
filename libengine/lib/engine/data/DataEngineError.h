#pragma once

#include <cstdint>
#include <string_view>

namespace scoof {
    enum class DataEngineError: std::uint8_t {
        NoClient,         // nothing to route the command or request to
        DuplicateClient,  // a client with this id is already registered
        NotSubscribed,    // unsubscribe without a matching subscribe on the routed client
        InvalidState,     // the lifecycle transition is not allowed from the current state
    };

    // In words, for error messages.
    [[nodiscard]]
    constexpr std::string_view to_string(const DataEngineError error) noexcept {
        switch (error) {
            case DataEngineError::NoClient:        return "no client";
            case DataEngineError::DuplicateClient: return "duplicate client";
            case DataEngineError::NotSubscribed:   return "not subscribed";
            case DataEngineError::InvalidState:    return "invalid state";
        }
        return "?";
    }
}
