#pragma once

#include <memory>

namespace scoof::io {
    class IOContext;

    namespace detail {
        struct TimerState;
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
}
