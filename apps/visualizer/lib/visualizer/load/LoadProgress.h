#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <utility>

namespace scoof::visualizer {
    // How far a load running on a thread of its own got, for whoever waits on another: a count
    // of what it has read, as bars, which any thread reads, and `notify`, if given, called on
    // the load's thread every `every` of them, so that a window shows the count as it moves
    // (ui::wake), and once the load is done, by BackgroundLoad.
    class LoadProgress final {
    public:
        static constexpr std::uint64_t EVERY = 50'000;

        explicit LoadProgress(std::function<void()> notify = {}, const std::uint64_t every = EVERY):
            _notify(std::move(notify)),
            _every(every == 0 ? 1 : every) {}

        LoadProgress(const LoadProgress&) = delete;
        LoadProgress& operator=(const LoadProgress&) = delete;

        // One more read, on the load's thread.
        void add() {
            const std::uint64_t count = _count.fetch_add(1, std::memory_order_relaxed) + 1;
            if (count % _every == 0) {
                notify();
            }
        }

        // Of any thread.
        [[nodiscard]]
        std::uint64_t count() const noexcept {
            return _count.load(std::memory_order_relaxed);
        }

        // Tells whoever waits, as the load is done.
        void notify() const {
            if (_notify) {
                _notify();
            }
        }

    private:
        std::function<void()> _notify;
        std::uint64_t _every;
        std::atomic<std::uint64_t> _count{0};
    };
}
