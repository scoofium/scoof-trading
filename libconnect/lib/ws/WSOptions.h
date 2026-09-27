#pragma once

#include <chrono>

namespace scoof::ws {
    struct WSOptions final {
        std::chrono::milliseconds idle_timeout = std::chrono::seconds(10);
    };
}
