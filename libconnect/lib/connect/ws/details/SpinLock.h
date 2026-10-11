#pragma once

#include <atomic>

namespace scoof::ws::detail {
    // Guards only a few pointer swaps or a memcpy, so spinning beats a mutex's syscalls.
    class SpinLock final {
    public:
        void lock() noexcept {
            while (_flag.test_and_set(std::memory_order_acquire)) {
                while (_flag.test(std::memory_order_relaxed)) {
#if defined(__x86_64__) || defined(__i386__)
                    __builtin_ia32_pause();
#endif
                }
            }
        }

        void unlock() noexcept {
            _flag.clear(std::memory_order_release);
        }

    private:
        std::atomic_flag _flag;
    };
}
