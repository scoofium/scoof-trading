#pragma once

#include <chrono>

#include "model/domain/Identifier.h"

namespace scoof {
    // Working on the venue, under the venue's id.
    struct OrderAccepted final {
        ClientOrderId client_order_id;
        VenueOrderId venue_order_id;
        std::chrono::milliseconds ts_venue{};
        std::chrono::milliseconds ts_local{};
    };
}
