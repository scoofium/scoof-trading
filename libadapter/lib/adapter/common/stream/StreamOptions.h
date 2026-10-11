#pragma once

#include <chrono>
#include <cstdint>
#include <optional>

#include "adapter/common/stream/BackoffOptions.h"
#include "connect/ws/WSOptions.h"

namespace scoof::adapter {
    struct StreamOptions final {
        // The delays between attempts to reconnect.
        BackoffOptions backoff{};
        // A connection open this long counts as having held: the delays start over after it.
        std::chrono::milliseconds stable_after = std::chrono::seconds(30);
        // For each WSClient made.
        ws::WSOptions ws{};
        // For repeatable delays in tests; random otherwise.
        std::optional<std::uint64_t> seed{};
    };
}
