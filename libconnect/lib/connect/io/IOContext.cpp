#include "IOContext.h"

#include <cassert>
#include <utility>

#include <boost/asio/post.hpp>

#include "connect/io/details/ContextImpl.h"
#include "connect/io/details/SignalState.h"
#include "connect/io/details/TimerState.h"

namespace scoof::io {
    namespace asio = boost::asio;

    namespace detail {
        ContextImpl& impl_of(const IOContext& context) noexcept {
            return *context._impl;
        }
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

    std::expected<SignalWatch, std::error_code> IOContext::on_signals(const std::initializer_list<int> signals, std::move_only_function<void(int)> callback) const {
        auto state = std::make_shared<detail::SignalState>(_impl->io, std::move(callback));
        for (const int signal: signals) {
            boost::system::error_code ec;
            state->signals.add(signal, ec);
            if (ec) {
                boost::system::error_code ignored;
                state->signals.clear(ignored); // undoes the signals added before the one that failed
                return std::unexpected(std::error_code(ec));
            }
        }
        state->wait();
        return SignalWatch(std::move(state));
    }
}
