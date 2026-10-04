#pragma once

#include <chrono>
#include <cstddef>
#include <functional>
#include <memory>

namespace scoof::io {
    class IOContext;

    namespace detail {
        struct ContextImpl;
        struct TimerState;

        // The context's insides, for the clients made on it.
        [[nodiscard]]
        ContextImpl& impl_of(const IOContext& context) noexcept;
    }

    // A one-shot timer made by IOContext::after(). Cancels its callback when cancelled, destroyed
    // or assigned another timer; an empty Timer, default-constructed or moved from, does nothing.
    //
    // Use it on the context's thread, or while no thread runs the context: only then is a
    // cancelled callback sure not to run.
    class Timer final {
    public:
        Timer() noexcept = default;
        ~Timer();

        Timer(Timer&& other) noexcept = default;
        Timer& operator=(Timer&& other) noexcept;

        Timer(const Timer&) = delete;
        Timer& operator=(const Timer&) = delete;

        void cancel() noexcept;

        // Whether the callback is still to run: neither run nor cancelled.
        [[nodiscard]]
        bool pending() const noexcept;

    private:
        friend class IOContext;

        explicit Timer(std::shared_ptr<detail::TimerState> state) noexcept;

        std::shared_ptr<detail::TimerState> _state;
    };

    // One event loop (Asio's io_context) for any number of clients and timers. Nothing happens,
    // and no callback runs, until run() or poll() is called, and everything then runs on the
    // thread that calls them; one thread at a time may.
    //
    // Clients made on a context refer to it, so it must outlive them. Destroy a client, as
    // a Timer, on the context's thread or while no thread runs the context.
    //
    // TLS contexts are shared by the clients made with the same CA settings, so the CA store is
    // loaded once rather than per client. Changes to SSL_CERT_FILE or SSL_CERT_DIR made after
    // the first client therefore do not apply to later ones.
    class IOContext final {
    public:
        IOContext();
        ~IOContext();

        IOContext(const IOContext&) = delete;
        IOContext& operator=(const IOContext&) = delete;
        IOContext(IOContext&&) = delete;
        IOContext& operator=(IOContext&&) = delete;

        // Runs the loop until stop(), waiting for work while there is none.
        void run() const;

        // Runs whatever is ready without blocking and returns the number of handlers run.
        // Meant for an existing busy-poll loop.
        [[nodiscard]]
        std::size_t poll() const;

        // Makes run() return as soon as possible; a later run() or poll() starts it again.
        // May be called from any thread.
        void stop() const;

        // Runs `callback` on the loop, after whatever was queued before it. May be called from
        // any thread: the way to hand work to the loop's thread.
        void post(std::move_only_function<void()> callback) const;

        // Runs `callback` on the loop once `delay` has passed, unless the returned Timer is
        // cancelled first. See Timer for the threads it may be used from.
        [[nodiscard]]
        Timer after(std::chrono::nanoseconds delay, std::move_only_function<void()> callback) const;

    private:
        friend detail::ContextImpl& detail::impl_of(const IOContext& context) noexcept;

        std::unique_ptr<detail::ContextImpl> _impl;
    };
}
