#pragma once

#include <functional>
#include <utility>

namespace scoof {
    // A callback a Clock is to call: cancelled when cancel() is called or the timer is destroyed,
    // unless it has run. Move-only. Whether it may outlive its clock is the clock's to say:
    // ManualClock's may; a live clock's not, any more than the event loop it runs on.
    class ClockTimer final {
    public:
        ClockTimer() noexcept = default;

        // `cancel` stops the callback; it is called once, and must be harmless after the callback ran.
        explicit ClockTimer(std::move_only_function<void()> cancel) noexcept:
            _cancel(std::move(cancel)) {}

        ClockTimer(ClockTimer&& other) noexcept:
            _cancel(std::exchange(other._cancel, nullptr)) {}

        ClockTimer& operator=(ClockTimer&& other) noexcept {
            if (this != &other) {
                cancel();
                _cancel = std::exchange(other._cancel, nullptr);
            }
            return *this;
        }

        ClockTimer(const ClockTimer&) = delete;
        ClockTimer& operator=(const ClockTimer&) = delete;

        ~ClockTimer() {
            cancel();
        }

        void cancel() noexcept {
            if (_cancel) {
                auto cancel = std::move(_cancel);
                _cancel = nullptr;
                cancel();
            }
        }

    private:
        std::move_only_function<void()> _cancel;
    };
}
