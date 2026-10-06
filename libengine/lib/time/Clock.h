#pragma once

#include <chrono>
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

    // The time the engine's components go by, and their timers: the system's time on an event
    // loop when live, the data's in a backtest, so that the same components behave the same in
    // both. Times are milliseconds since the epoch. Single-threaded, like the engine.
    class Clock {
    public:
        virtual ~Clock() = default;

        [[nodiscard]]
        virtual std::chrono::milliseconds now() const = 0;

        // Calls `callback` once the time is `when`, at once if it has passed; never from inside
        // this call.
        [[nodiscard("the timer is cancelled when the returned ClockTimer is destroyed")]]
        virtual ClockTimer at(std::chrono::milliseconds when, std::move_only_function<void()> callback) = 0;
    };
}
