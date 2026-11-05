#pragma once

#include <chrono>
#include <optional>

#include "model/domain/Identifier.h"
#include "model/domain/Timestamp.h"

namespace scoof {
    // Sent to the venue. No venue time when it is the engine that says so, before the venue has
    // heard of it.
    struct OrderSubmitted final {
        ClientOrderId client_order_id;
        std::optional<VenueTime> ts_venue{};
        LocalTime ts_local{};
    };
}
