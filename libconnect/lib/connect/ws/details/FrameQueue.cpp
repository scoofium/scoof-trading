#include "connect/ws/details/FrameQueue.h"

namespace scoof::ws::detail {
    void FrameQueue::push(const std::string_view frame) {
        _bytes.append(frame);
        _sizes.push_back(frame.size());
    }

    void FrameQueue::take(FrameQueue& other) {
        if (empty()) {
            swap(other);
        } else {
            _bytes.append(other._bytes);
            _sizes.insert(_sizes.end(), other._sizes.begin(), other._sizes.end());
        }
        other.clear();
    }
}
