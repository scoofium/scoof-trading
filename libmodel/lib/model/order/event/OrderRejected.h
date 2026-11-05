#pragma once

#include <chrono>
#include <optional>
#include <string>

#include "model/domain/Identifier.h"
#include "model/domain/Timestamp.h"

namespace scoof {
    // Refused, by the venue or before it was sent. No venue time when it did not come from the
    // venue's own feed.
    struct OrderRejected final {
        ClientOrderId client_order_id;
        std::string reason;
        std::optional<VenueTime> ts_venue{};
        LocalTime ts_local{};
    };
}
