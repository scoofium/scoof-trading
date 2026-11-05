#pragma once

#include <chrono>

#include "model/domain/Identifier.h"
#include "model/domain/Timestamp.h"

namespace scoof {
    struct OrderCanceled final {
        ClientOrderId client_order_id;
        VenueTime ts_venue{};
        LocalTime ts_local{};
    };
}
