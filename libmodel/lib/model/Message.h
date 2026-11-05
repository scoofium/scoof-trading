#pragma once

#include <chrono>

namespace scoof {
    // What every piece of market data has: when it happened at the venue, and when it was made here.
    class Message {
    public:
        explicit Message(const std::chrono::milliseconds ts_venue, const std::chrono::milliseconds ts_local) noexcept:
            _ts_venue(ts_venue),
            _ts_local(ts_local) {}

        [[nodiscard]]
        std::chrono::milliseconds ts_venue() const noexcept {
            return _ts_venue;
        }

        [[nodiscard]]
        std::chrono::milliseconds ts_local() const noexcept {
            return _ts_local;
        }

    private:
        std::chrono::milliseconds _ts_venue;
        std::chrono::milliseconds _ts_local;
    };
}
