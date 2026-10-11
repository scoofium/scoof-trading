#pragma once

#include <string>

#include "engine/node/VenueErrc.h"

namespace scoof {
    // Why a venue could not be attached to a node.
    struct VenueError final {
        VenueErrc errc = VenueErrc::setup_failed;
        std::string detail; // for people: what it could not do, and with what
    };
}
