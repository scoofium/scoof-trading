#pragma once

#include <chrono>

#include "model/domain/Identifier.h"

namespace scoof {
    // Sent to the venue.
    struct OrderSubmitted final {
        ClientOrderId client_order_id;
        std::chrono::milliseconds ts_event{};
        std::chrono::milliseconds ts_init{};
    };
}
