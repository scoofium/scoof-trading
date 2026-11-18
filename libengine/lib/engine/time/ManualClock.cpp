#include "engine/time/ManualClock.h"

#include <algorithm>

namespace scoof {
    ClockTimer ManualClock::at(const LocalTime when, std::move_only_function<void()> callback) {
        // One past due fires at the next advance_to(), never from inside this call.
        const Key key{std::max(when, _state->now), _state->next_id++};
        _state->timers.emplace(key, std::move(callback));
        return ClockTimer([state = std::weak_ptr<State>(_state), key] {
            if (const auto alive = state.lock()) {
                alive->timers.erase(key);
            }
        });
    }

    void ManualClock::advance_to(const LocalTime to) {
        State& state = *_state;
        const auto target = std::max(to, state.now);
        while (!state.timers.empty() && state.timers.begin()->first.when <= target) {
            auto due = state.timers.extract(state.timers.begin());
            state.now = std::max(state.now, due.key().when);
            due.mapped()();
        }
        state.now = target;
    }
}
