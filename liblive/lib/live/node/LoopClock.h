#pragma once

#include <algorithm>
#include <chrono>
#include <functional>
#include <utility>

#include "adapter/common/Clock.h"
#include "engine/time/Clock.h"
#include "io/IOContext.h"
#include "io/Timer.h"

namespace scoof::live {
    // The engine's Clock when live: the system's time, its timers those of `context`'s loop, on
    // whose thread they fire. `context` must outlive it, and its timers it.
    class LoopClock final: public scoof::Clock {
    public:
        // `now` reads the time; the system clock if empty, as in production.
        explicit LoopClock(const io::IOContext& context, adapter::Clock now = {}):
            _context(context),
            _now(std::move(now)) {}

        [[nodiscard]]
        std::chrono::milliseconds now() const override {
            return adapter::now(_now);
        }

        [[nodiscard]]
        ClockTimer at(const std::chrono::milliseconds when, std::move_only_function<void()> callback) override {
            io::Timer timer = _context.after(std::max(when - now(), std::chrono::milliseconds(0)), std::move(callback));
            return ClockTimer([timer = std::move(timer)]() mutable { timer.cancel(); });
        }

    private:
        const io::IOContext& _context;
        adapter::Clock _now;
    };
}
