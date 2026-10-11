#pragma once

#include <chrono>
#include <functional>

#include "engine/time/ClockTimer.h"

namespace scoof {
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
