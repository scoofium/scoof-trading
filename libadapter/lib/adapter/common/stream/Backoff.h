#pragma once

#include <chrono>
#include <cstdint>
#include <random>

#include "adapter/common/stream/BackoffOptions.h"

namespace scoof::adapter {
    // The delays between attempts to reconnect: from `initial`, doubling with each attempt up
    // to `max`, each made shorter by a random part of up to `jitter` of it, so that the clients
    // a venue drops together do not all come back at once. reset() once a connection has held.
    class Backoff final {
    public:
        // A fixed `seed` makes the delays repeatable, as tests need.
        explicit Backoff(BackoffOptions options = {}, std::uint64_t seed = std::random_device{}());

        // The delay before the next attempt.
        [[nodiscard]]
        std::chrono::milliseconds next();

        // Starts over from `initial`.
        void reset() noexcept;

        // Delays given since the last reset().
        [[nodiscard]]
        unsigned attempts() const noexcept {
            return _attempts;
        }

    private:
        BackoffOptions _options;
        std::chrono::milliseconds _base;
        unsigned _attempts{0};
        std::mt19937_64 _random;
    };
}
