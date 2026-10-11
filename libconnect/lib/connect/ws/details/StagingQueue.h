#pragma once

#include <atomic>
#include <string_view>

#include "connect/ws/details/FrameQueue.h"
#include "connect/ws/details/SpinLock.h"

namespace scoof::ws::detail {
    class Outbox;

    // Hands frames sent from other threads over to the event loop thread.
    //
    // Frames are copied in under a lock, and only the first frame of a batch asks for a
    // drain to be posted, so a burst of sends costs a single hand-off. Every member may be
    // called from any thread.
    class StagingQueue final {
    public:
        // Copies one frame in. Returns true when the caller must post a drain. Frames
        // pushed after close() are dropped.
        [[nodiscard]]
        bool push(std::string_view frame);

        // Moves the staged frames to the back of `outbox`.
        void drain_into(Outbox& outbox);

        // Drops the staged frames.
        void discard();

        // Records close() at once, so that frames sent after it are dropped.
        void close();

        [[nodiscard]]
        bool closed() const noexcept {
            return _closed.load(std::memory_order_relaxed);
        }

        // Whether a drain has been asked for and has not run yet.
        [[nodiscard]]
        bool drain_posted() const noexcept {
            return _drain_posted.load(std::memory_order_acquire);
        }

    private:
        SpinLock _lock;
        FrameQueue _frames;
        std::atomic<bool> _drain_posted{false};
        std::atomic<bool> _closed{false};
    };
}
