#pragma once

#include <atomic>
#include <cstdint>

namespace scoof::details {
    // Process-wide, so that a bus address and generation never repeat together: a handle
    // resolved by a bus that has since been destroyed is not mistaken for one resolved by a new
    // bus at the same address.
    inline std::uint64_t next_bus_generation() noexcept {
        static std::atomic<std::uint64_t> counter{0};
        return counter.fetch_add(1, std::memory_order_relaxed) + 1;
    }

    // What a handle was last resolved to, by which bus, in which of its generations.
    struct Resolution final {
        const void* bus{};
        std::uint64_t generation{};
        void* target{};
    };
}
