#pragma once

#include <chrono>
#include <functional>
#include <thread>

#include "connect/io/IOContext.h"

namespace scoof::adapter::test {
    // Polls `context` until `done()` or `timeout`; whether `done()`.
    inline bool run_until(const io::IOContext& context, const std::function<bool()>& done, const std::chrono::milliseconds timeout = std::chrono::seconds(5)) {
        const auto deadline = std::chrono::steady_clock::now() + timeout;
        while (!done()) {
            if (std::chrono::steady_clock::now() > deadline) {
                return false;
            }
            static_cast<void>(context.poll());
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        return true;
    }

    // Runs `context` for `duration`, whatever happens.
    inline void run_for(const io::IOContext& context, const std::chrono::milliseconds duration) {
        const auto until = std::chrono::steady_clock::now() + duration;
        run_until(context, [&] { return std::chrono::steady_clock::now() >= until; }, duration + std::chrono::seconds(1));
    }
}
