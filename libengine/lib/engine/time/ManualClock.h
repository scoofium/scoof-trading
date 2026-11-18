#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <utility>

#include "engine/time/Clock.h"

namespace scoof {
    // A Clock whose time moves only when told, by advance_to(): a backtest's, which moves it to
    // each record's time before the record, and tests'. Its timers fire inside advance_to(),
    // earliest first, each at its own time: now() reads that time during the callback.
    //
    // Its timers may outlive it, as those of an engine's clients do when the engine goes last:
    // they hold the clock's timers weakly, and cancel nothing once it is gone.
    class ManualClock final: public Clock {
    public:
        explicit ManualClock(const LocalTime start = {}):
            _state(std::make_shared<State>(start)) {}

        ManualClock(const ManualClock&) = delete;
        ManualClock& operator=(const ManualClock&) = delete;

        [[nodiscard]]
        LocalTime now() const override {
            return _state->now;
        }

        [[nodiscard]]
        ClockTimer at(LocalTime when, std::move_only_function<void()> callback) override;

        // Moves the time to `to`, firing every timer due by then, those its callbacks set among
        // them; never backwards.
        void advance_to(LocalTime to);

        void advance_by(const std::chrono::milliseconds by) {
            advance_to(_state->now + by);
        }

        // Timers yet to fire.
        [[nodiscard]]
        std::size_t pending() const noexcept {
            return _state->timers.size();
        }

    private:
        // By time, then in the order set.
        struct Key final {
            LocalTime when;
            std::uint64_t id;

            friend constexpr auto operator<=>(const Key&, const Key&) noexcept = default;
        };

        struct State final {
            explicit State(const LocalTime start) noexcept:
                now(start) {}

            LocalTime now;
            std::uint64_t next_id = 0;
            std::map<Key, std::move_only_function<void()>> timers;
        };

        std::shared_ptr<State> _state;
    };
}
