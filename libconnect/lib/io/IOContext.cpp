#include "IOContext.h"

#include <cassert>
#include <utility>

#include <boost/asio/post.hpp>
#include <boost/asio/steady_timer.hpp>

#include "detail/ContextImpl.h"

namespace scoof::io {
    namespace asio = boost::asio;

    namespace detail {
        struct TimerState final {
            explicit TimerState(asio::io_context& io, std::move_only_function<void()> callback):
                timer(io),
                callback(std::move(callback)) {}

            asio::steady_timer timer;
            std::move_only_function<void()> callback; // empty once run or cancelled
        };

        ContextImpl& impl_of(const IOContext& context) noexcept {
            return *context._impl;
        }

        std::expected<std::shared_ptr<asio::ssl::context>, tls::TlsSetupError> ContextImpl::tls_context(const std::string_view ca_certificates) {
            const std::lock_guard lock(tls_mutex);
            if (const auto it = tls_contexts.find(std::string(ca_certificates)); it != tls_contexts.end()) {
                return it->second;
            }

            // Made under the lock, so that clients made at once load the CA store only once.
            auto made = tls::make_tls_context(ca_certificates);
            if (!made) {
                return std::unexpected(made.error());
            }
            auto shared = std::make_shared<asio::ssl::context>(std::move(*made));
            tls_contexts.emplace(std::string(ca_certificates), shared);
            return shared;
        }
    }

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

    IOContext::IOContext():
        _impl(std::make_unique<detail::ContextImpl>()) {}

    IOContext::~IOContext() {
        assert(_impl->clients == 0 && "an IOContext destroyed before the clients made on it");
    }

    void IOContext::run() const {
        _impl->io.restart();
        _impl->io.run();
    }

    std::size_t IOContext::poll() const {
        _impl->io.restart();
        return _impl->io.poll();
    }

    void IOContext::stop() const {
        _impl->io.stop();
    }

    void IOContext::post(std::move_only_function<void()> callback) const {
        asio::post(_impl->io, std::move(callback));
    }

    Timer IOContext::after(const std::chrono::nanoseconds delay, std::move_only_function<void()> callback) const {
        auto state = std::make_shared<detail::TimerState>(_impl->io, std::move(callback));
        state->timer.expires_after(delay);
        // The handler keeps the state, so that the Timer may go away, even from its own callback.
        state->timer.async_wait([state](const boost::system::error_code ec) {
            if (ec || !state->callback) {
                return;
            }
            auto callback = std::move(state->callback);
            state->callback = nullptr;
            callback();
        });
        return Timer(std::move(state));
    }
}
