#pragma once

#include <chrono>
#include <optional>

#include "model/domain/Identifier.h"
#include "model/domain/Timestamp.h"

namespace scoof {
    // Working on the venue, under the venue's id. No venue time when an answer that says so gave none.
    struct OrderAccepted final {
        ClientOrderId client_order_id;
        VenueOrderId venue_order_id;
        std::optional<VenueTime> ts_venue{};
        LocalTime ts_local{};
    };
}
