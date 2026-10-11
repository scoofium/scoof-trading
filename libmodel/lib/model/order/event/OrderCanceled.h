#pragma once

#include <chrono>

#include "model/domain/Identifier.h"

namespace scoof {
    struct OrderCanceled final {
        ClientOrderId client_order_id;
        std::chrono::milliseconds ts_event{};
        std::chrono::milliseconds ts_init{};
    };
}
