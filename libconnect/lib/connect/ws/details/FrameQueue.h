#pragma once

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace scoof::ws::detail {
    // Text frames packed back to back into one byte buffer. clear() keeps the capacity,
    // so a queue that is reused stops allocating once it has grown to fit the traffic.
    class FrameQueue final {
    public:
        void push(std::string_view frame);

        // Moves all of `other`'s frames to the back of this queue, leaving `other` empty.
        void take(FrameQueue& other);

        void swap(FrameQueue& other) noexcept {
            _bytes.swap(other._bytes);
            _sizes.swap(other._sizes);
        }

        void clear() noexcept {
            _bytes.clear();
            _sizes.clear();
        }

        [[nodiscard]]
        bool empty() const noexcept {
            return _sizes.empty();
        }

        [[nodiscard]]
        std::size_t count() const noexcept {
            return _sizes.size();
        }

        [[nodiscard]]
        std::string_view frame(const std::size_t index, const std::size_t offset) const noexcept {
            return {_bytes.data() + offset, _sizes[index]};
        }

    private:
        std::string _bytes;
        std::vector<std::size_t> _sizes;
    };
}
