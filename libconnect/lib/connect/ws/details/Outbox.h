#pragma once

#include <cstddef>
#include <optional>
#include <string_view>

#include "connect/ws/details/FrameQueue.h"

namespace scoof::ws::detail {
    // Frames waiting to be written, one at a time.
    //
    // New frames go into `pending`; once every frame of `writing` is out, the two swap and
    // the next batch goes out one frame after another. Keeping them apart means frames are
    // appended to one buffer while the write in flight reads from the other, so a frame
    // returned by front() stays valid until pop().
    class Outbox final {
    public:
        void push(const std::string_view frame) {
            _pending.push(frame);
        }

        // Moves all of `frames` to the back of the outbox, leaving `frames` empty.
        void take(FrameQueue& frames) {
            _pending.take(frames);
        }

        // The next frame to write, or nothing when every frame is out.
        [[nodiscard]]
        std::optional<std::string_view> front();

        // Marks the frame returned by front() as written.
        void pop();

        // Whether frames are waiting behind the batch being written.
        [[nodiscard]]
        bool has_pending() const noexcept {
            return !_pending.empty();
        }

        void clear() noexcept;

    private:
        FrameQueue _pending;
        FrameQueue _writing;
        std::size_t _index{0};  // next frame of `_writing` to send
        std::size_t _offset{0}; // where it starts in _writing's bytes
    };
}
