#pragma once

#include <chrono>
#include <functional>

#include "model/domain/Timestamp.h"

namespace scoof::adapter {
    // What the adapters stamp data with as received (ts_local): milliseconds since the epoch.
    // Tests set one; the system clock reads when it is empty.
    using Clock = std::function<std::chrono::milliseconds()>;

    // `clock`'s time, or the system clock's if it is empty.
    [[nodiscard]]
    inline LocalTime now(const Clock& clock) {
        if (clock) {
            return clock();
        }
        return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch());
    }
}
