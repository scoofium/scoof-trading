#include "connect/ws/details/Outbox.h"
#include "connect/ws/details/StagingQueue.h"

#include <mutex>

namespace scoof::ws::detail {
    bool StagingQueue::push(const std::string_view frame) {
        std::lock_guard lock(_lock);
        if (_closed.load(std::memory_order_relaxed)) {
            return false;
        }

        _frames.push(frame);
        return !_drain_posted.exchange(true, std::memory_order_relaxed);
    }

    void StagingQueue::drain_into(Outbox& outbox) {
        std::lock_guard lock(_lock);
        _drain_posted.store(false, std::memory_order_relaxed);
        outbox.take(_frames);
    }

    void StagingQueue::discard() {
        std::lock_guard lock(_lock);
        _drain_posted.store(false, std::memory_order_relaxed);
        _frames.clear();
    }

    void StagingQueue::close() {
        std::lock_guard lock(_lock);
        _closed.store(true, std::memory_order_relaxed);
    }
}
