#pragma once

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <utility>

#include "time/Clock.h"

namespace scoof {
    // A Clock whose time moves only when told, by advance_to(): a backtest's, which moves it to
    // each record's time before the record, and tests'. Its timers fire inside advance_to(),
    // earliest first, each at its own time: now() reads that time during the callback.
    class ManualClock final: public Clock {
    public:
        explicit ManualClock(const std::chrono::milliseconds start = {}) noexcept:
            _now(start) {}

        ManualClock(const ManualClock&) = delete;
        ManualClock& operator=(const ManualClock&) = delete;

        [[nodiscard]]
        std::chrono::milliseconds now() const override {
            return _now;
        }

        [[nodiscard]]
        ClockTimer at(const std::chrono::milliseconds when, std::move_only_function<void()> callback) override {
            // One past due fires at the next advance_to(), never from inside this call.
            const Key key{std::max(when, _now), _next_id++};
            _timers.emplace(key, std::move(callback));
            return ClockTimer([this, key] { _timers.erase(key); });
        }

        // Moves the time to `to`, firing every timer due by then, those its callbacks set among
        // them; never backwards.
        void advance_to(const std::chrono::milliseconds to) {
            const auto target = std::max(to, _now);
            while (!_timers.empty() && _timers.begin()->first.when <= target) {
                auto due = _timers.extract(_timers.begin());
                _now = std::max(_now, due.key().when);
                due.mapped()();
            }
            _now = target;
        }

        void advance_by(const std::chrono::milliseconds by) {
            advance_to(_now + by);
        }

        // Timers yet to fire.
        [[nodiscard]]
        std::size_t pending() const noexcept {
            return _timers.size();
        }

    private:
        // By time, then in the order set.
        struct Key final {
            std::chrono::milliseconds when;
            std::uint64_t id;

            friend constexpr auto operator<=>(const Key&, const Key&) noexcept = default;
        };

        std::chrono::milliseconds _now;
        std::uint64_t _next_id = 0;
        std::map<Key, std::move_only_function<void()>> _timers;
    };
}
