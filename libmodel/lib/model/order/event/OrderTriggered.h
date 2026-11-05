#pragma once

#include <chrono>

#include "model/domain/Identifier.h"
#include "model/domain/Timestamp.h"

namespace scoof {
    // A stop order's trigger price was reached.
    struct OrderTriggered final {
        ClientOrderId client_order_id;
        VenueTime ts_venue{};
        LocalTime ts_local{};
    };
}
