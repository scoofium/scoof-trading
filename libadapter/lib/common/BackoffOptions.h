#pragma once

#include <chrono>

namespace scoof::adapter {
    // How Backoff spaces the attempts to reconnect.
    struct BackoffOptions final {
        std::chrono::milliseconds initial = std::chrono::milliseconds(500);
        std::chrono::milliseconds max = std::chrono::seconds(30);
        // 0 for exactly the doubled delays; 0.5 for between half of each and all of it.
        double jitter = 0.5;
    };
}
