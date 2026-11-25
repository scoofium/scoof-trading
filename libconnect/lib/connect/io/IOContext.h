#pragma once

#include <chrono>
#include <cstddef>
#include <expected>
#include <functional>
#include <initializer_list>
#include <memory>
#include <system_error>

#include "SignalWatch.h"
#include "Timer.h"

namespace scoof::io {
    class IOContext;

    namespace detail {
        struct ContextImpl;

        // The context's insides, for the clients made on it.
        [[nodiscard]]
        ContextImpl& impl_of(const IOContext& context) noexcept;
    }

    // One event loop (Asio's io_context) for any number of clients and timers. Nothing happens,
    // and no callback runs, until run() or poll() is called, and everything then runs on the
    // thread that calls them; one thread at a time may.
    //
    // Clients made on a context, such as libconnect's, refer to it, so it must outlive them.
    // Destroy a client, as a Timer, on the context's thread or while no thread runs the context.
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
        // Meant for an existing busy-poll loop. Not [[nodiscard]]: the count says nothing of
        // whether it worked, and a loop that polls until something happens has no use for it.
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

        // Runs `callback` on the loop with each of `signals` delivered to the process, e.g.
        // SIGINT and SIGTERM for a clean shutdown, until the returned watch ends. The signals are
        // caught only while a watch is on them, and only when asked for: nothing is caught by
        // default. As for every callback, it runs only while the loop runs.
        //
        // An error for a signal that cannot be caught, such as SIGKILL, or a number that is no
        // signal. Not for crashes (SIGSEGV, SIGABRT), which leave the process unable to run its
        // loop; nor alongside std::signal() for the same signal, as the last handler set wins.
        // See SignalWatch for the threads it may be used from.
        [[nodiscard]]
        std::expected<SignalWatch, std::error_code> on_signals(std::initializer_list<int> signals, std::move_only_function<void(int)> callback) const;

    private:
        friend detail::ContextImpl& detail::impl_of(const IOContext& context) noexcept;

        std::unique_ptr<detail::ContextImpl> _impl;
    };
}
