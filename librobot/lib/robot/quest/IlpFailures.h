#pragma once

#include <cstddef>
#include <mutex>
#include <optional>
#include <utility>

#include "connect/ilp/error/IlpFailure.h"

namespace scoof::robot {
    // What an IlpClient tells of failing, from its own thread, kept for the node's thread to
    // report: the latest failure and how many batches failed since taken.
    //
    // Of any thread.
    class IlpFailures final {
    public:
        // A batch lost: what IlpOptions::on_failure is given.
        void add(const ilp::IlpFailure& failure) {
            const std::scoped_lock lock(_mutex);
            _latest = failure;
            ++_count;
        }

        // The latest failure and the count of them, since taken last; nothing if none.
        [[nodiscard]]
        std::optional<std::pair<ilp::IlpFailure, std::size_t>> take() {
            const std::scoped_lock lock(_mutex);
            if (!_latest) {
                return std::nullopt;
            }
            auto taken = std::pair(std::move(*_latest), std::exchange(_count, 0));
            _latest.reset();
            return taken;
        }

    private:
        std::mutex _mutex;
        std::optional<ilp::IlpFailure> _latest;
        std::size_t _count{0};
    };
}
