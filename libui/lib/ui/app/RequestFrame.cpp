#include "ui/app/RequestFrame.h"

#include <atomic>

#include "ui/details/FrameRequests.h"

namespace scoof::ui {
    namespace {
        // One window is open at a time, so one flag serves it.
        std::atomic<bool> frame_requested{false};
    }

    void request_frame() noexcept {
        frame_requested.store(true, std::memory_order_relaxed);
    }

    bool details::take_frame_request() noexcept {
        return frame_requested.exchange(false, std::memory_order_relaxed);
    }
}
