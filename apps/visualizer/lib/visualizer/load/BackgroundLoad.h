#pragma once

#include <cstdint>
#include <expected>
#include <functional>
#include <mutex>
#include <optional>
#include <stop_token>
#include <thread>
#include <utility>

#include "visualizer/VisualizerError.h"
#include "visualizer/load/LoadProgress.h"

namespace scoof::visualizer {
    // What a load comes to, run on a thread of its own, so that the window keeps drawing while
    // years of data are read: a frame asks take() whether it is in. The load is given a stop
    // token, which it is to heed, and the progress it is to count (LoadProgress), whose notify
    // is called once more when it is done. Destroyed before it is, it asks the load to stop, and
    // waits for its thread. Of bars now, and of ticks and books as they are shown.
    template<typename T>
    class BackgroundLoad final {
    public:
        using Result = std::expected<T, VisualizerError>;
        using Load = std::function<Result(std::stop_token stop, LoadProgress& progress)>;

        explicit BackgroundLoad(Load load, std::function<void()> notify = {}):
            _progress(std::move(notify)),
            _thread([this, load = std::move(load)](const std::stop_token stop) {
                Result result = load(stop, _progress);
                {
                    const std::scoped_lock lock(_mutex);
                    _result = std::move(result);
                }
                // Once take() can give it.
                _progress.notify();
            }) {}

        BackgroundLoad(const BackgroundLoad&) = delete;
        BackgroundLoad& operator=(const BackgroundLoad&) = delete;
        ~BackgroundLoad() = default; // the thread first: stopped, and joined

        // What the load came to, once it is through: given once, nothing before or after.
        [[nodiscard]]
        std::optional<Result> take() {
            const std::scoped_lock lock(_mutex);
            return std::exchange(_result, std::nullopt);
        }

        // What the load has counted so far.
        [[nodiscard]]
        std::uint64_t count() const noexcept {
            return _progress.count();
        }

    private:
        LoadProgress _progress;
        std::mutex _mutex;
        std::optional<Result> _result; // under _mutex
        std::jthread _thread;          // last, so that it is stopped and joined first
    };
}
