#pragma once

#include <atomic>
#include <cstdint>
#include <expected>
#include <functional>
#include <mutex>
#include <optional>
#include <thread>

#include "visualizer/BarRequest.h"
#include "visualizer/LoadedCandles.h"
#include "visualizer/VisualizerError.h"

namespace scoof::visualizer {
    // The candles of a BarRequest, loaded on a thread of their own, so that the window keeps
    // drawing while years of bars are read: a frame asks take() whether they are in. `notify`,
    // if given, is called on that thread as the bars come in, and once they are in, so that
    // the window can be woken to show them (ui::wake). Destroyed before they are, it stops
    // the load, and waits for its thread.
    class BarSource final {
    public:
        using Result = std::expected<LoadedCandles, VisualizerError>;

        explicit BarSource(BarRequest request, std::function<void()> notify = {});

        BarSource(const BarSource&) = delete;
        BarSource& operator=(const BarSource&) = delete;
        ~BarSource();

        // What the load came to, once it is through: given once, nothing before or after.
        [[nodiscard]]
        std::optional<Result> take();

        // The bars read so far.
        [[nodiscard]]
        std::uint64_t bars_read() const noexcept {
            return _bars_read.load(std::memory_order_relaxed);
        }

        [[nodiscard]]
        const BarRequest& request() const noexcept {
            return _request;
        }

    private:
        BarRequest _request;
        std::function<void()> _notify;
        std::atomic<std::uint64_t> _bars_read{0};
        std::mutex _mutex;
        std::optional<Result> _result; // under _mutex
        std::jthread _thread;          // last, so that it is stopped and joined first
    };
}
