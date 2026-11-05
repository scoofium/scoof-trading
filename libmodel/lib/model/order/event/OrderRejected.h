#pragma once

#include <chrono>
#include <string>

#include "model/domain/Identifier.h"

namespace scoof {
    // Refused, by the venue or before it was sent.
    struct OrderRejected final {
        ClientOrderId client_order_id;
        std::string reason;
        std::chrono::milliseconds ts_venue{};
        std::chrono::milliseconds ts_local{};
    };
}
