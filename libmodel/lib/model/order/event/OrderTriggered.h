#pragma once

#include <chrono>

#include "model/domain/Identifier.h"

namespace scoof {
    // A stop order's trigger price was reached.
    struct OrderTriggered final {
        ClientOrderId client_order_id;
        std::chrono::milliseconds ts_venue{};
        std::chrono::milliseconds ts_local{};
    };
}
