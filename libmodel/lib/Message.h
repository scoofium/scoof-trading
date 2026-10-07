#pragma once

#include <chrono>

namespace scoof {
    // What every piece of market data has: when it happened at the venue, and when it was made here.
    class Message {
    public:
        explicit Message(const std::chrono::milliseconds ts_event, const std::chrono::milliseconds ts_init) noexcept:
            _ts_event(ts_event),
            _ts_init(ts_init) {}

        [[nodiscard]]
        std::chrono::milliseconds ts_event() const noexcept {
            return _ts_event;
        }

        [[nodiscard]]
        std::chrono::milliseconds ts_init() const noexcept {
            return _ts_init;
        }

    private:
        std::chrono::milliseconds _ts_event;
        std::chrono::milliseconds _ts_init;
    };
}
