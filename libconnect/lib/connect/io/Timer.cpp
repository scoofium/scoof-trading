#include "Timer.h"

#include <utility>

#include "connect/io/details/TimerState.h"

namespace scoof::io {
    Timer::Timer(std::shared_ptr<detail::TimerState> state) noexcept:
        _state(std::move(state)) {}

    Timer::~Timer() {
        cancel();
    }

    Timer& Timer::operator=(Timer&& other) noexcept {
        if (this != &other) {
            cancel();
            _state = std::move(other._state);
        }
        return *this;
    }

    void Timer::cancel() noexcept {
        if (!_state || !_state->callback) {
            return;
        }
        _state->callback = nullptr; // releases what it holds now, not when the wait ends
        _state->timer.cancel();
    }

    bool Timer::pending() const noexcept {
        return _state && _state->callback;
    }
}
