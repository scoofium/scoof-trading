#pragma once

#include <cstdint>
#include <string_view>

namespace scoof {
    // Why a venue could not be attached to a node.
    enum class VenueErrc: std::uint8_t {
        already_attached,   // it is attached, to this node or another
        not_configured,     // it needs settings it was not given: an environment, an API key
        foreign_node,       // a node it cannot trade on: not its own backtest's
        unknown_instrument, // an instrument of another venue, or one that is not loaded
        unsupported,        // something asked of it that it has not: an environment, say
        setup_failed,       // what its clients run on could not be made: an HTTPS client
        client_refused,     // an engine refused one of its clients: one of its id is there already
    };

    // In words, for error messages.
    [[nodiscard]]
    constexpr std::string_view to_string(const VenueErrc errc) noexcept {
        switch (errc) {
            case VenueErrc::already_attached:   return "already attached";
            case VenueErrc::not_configured:     return "not configured";
            case VenueErrc::foreign_node:       return "foreign node";
            case VenueErrc::unknown_instrument: return "unknown instrument";
            case VenueErrc::unsupported:        return "unsupported";
            case VenueErrc::setup_failed:       return "setup failed";
            case VenueErrc::client_refused:     return "client refused";
        }
        return "?";
    }
}
