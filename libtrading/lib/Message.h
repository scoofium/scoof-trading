#pragma once

#include <chrono>

namespace scoof {
    class Message {
    public:
        explicit Message(std::chrono::milliseconds ts_event, std::chrono::milliseconds ts_init) noexcept:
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

    protected:
        std::chrono::milliseconds _ts_event;
        std::chrono::milliseconds _ts_init;
    };
}