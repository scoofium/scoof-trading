#pragma once

#include <memory>

namespace scoof::io {
    class IOContext;

    namespace detail {
        struct SignalState;
    }

    // A watch on OS signals made by IOContext::on_signals(): its callback runs on the loop for
    // each one delivered, until the watch is cancelled, destroyed or assigned another. An empty
    // SignalWatch, default-constructed or moved from, watches nothing.
    //
    // Use it on the context's thread, or while no thread runs the context: only then is a
    // cancelled callback sure not to run.
    class SignalWatch final {
    public:
        SignalWatch() noexcept = default;
        ~SignalWatch();

        SignalWatch(SignalWatch&& other) noexcept = default;
        SignalWatch& operator=(SignalWatch&& other) noexcept;

        SignalWatch(const SignalWatch&) = delete;
        SignalWatch& operator=(const SignalWatch&) = delete;

        // Stops watching. With no other watch on a signal left, it gets its default disposition
        // back, which for most signals ends the process.
        void cancel() noexcept;

        [[nodiscard]]
        bool active() const noexcept;

    private:
        friend class IOContext;

        explicit SignalWatch(std::shared_ptr<detail::SignalState> state) noexcept;

        std::shared_ptr<detail::SignalState> _state;
    };
}
