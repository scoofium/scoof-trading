#include "SignalWatch.h"

#include <utility>

#include "connect/io/details/SignalState.h"

namespace scoof::io {
    namespace detail {
        void SignalState::wait() {
            signals.async_wait([self = shared_from_this()](const boost::system::error_code ec, const int signal) {
                if (ec || !self->active) {
                    return;
                }
                // Waiting again first, so that a signal raised while the callback runs is not
                // missed. The callback is moved out while it runs, as it may cancel or destroy
                // its own watch; it goes back only if the watch is still active.
                self->wait();
                auto callback = std::move(self->callback);
                callback(signal);
                if (self->active) {
                    self->callback = std::move(callback);
                }
            });
        }
    }

    SignalWatch::SignalWatch(std::shared_ptr<detail::SignalState> state) noexcept:
        _state(std::move(state)) {}

    SignalWatch::~SignalWatch() {
        cancel();
    }

    SignalWatch& SignalWatch::operator=(SignalWatch&& other) noexcept {
        if (this != &other) {
            cancel();
            _state = std::move(other._state);
        }
        return *this;
    }

    void SignalWatch::cancel() noexcept {
        if (!_state || !_state->active) {
            return;
        }
        _state->active = false;
        _state->callback = nullptr; // releases what it holds now, not when the wait ends
        boost::system::error_code ignored;
        _state->signals.cancel(ignored);
        _state->signals.clear(ignored); // gives the signals their default disposition back
    }

    bool SignalWatch::active() const noexcept {
        return _state && _state->active;
    }
}
