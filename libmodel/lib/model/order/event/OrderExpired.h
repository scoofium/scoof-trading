#pragma once

#include <chrono>

#include "model/domain/Identifier.h"

namespace scoof {
    // Its time in force ran out.
    struct OrderExpired final {
        ClientOrderId client_order_id;
        std::chrono::milliseconds ts_event{};
        std::chrono::milliseconds ts_init{};
    };
}
