#pragma once

#include <atomic>
#include <cstdint>
#include <string_view>

#include "str/CString.h"

namespace scoof {
    template<typename... Ts>
    class MessageBus;

    namespace details {
        /// Process-wide, so that a bus address and generation never repeat together: a handle
        /// resolved by a bus that has since been destroyed is not mistaken for one resolved by a new
        /// bus at the same address.
        inline std::uint64_t next_bus_generation() noexcept {
            static std::atomic<std::uint64_t> counter{0};
            return counter.fetch_add(1, std::memory_order_relaxed) + 1;
        }

        /// What a handle was last resolved to, by which bus, in which of its generations.
        struct Resolution final {
            const void* bus{};
            std::uint64_t generation{};
            void* target{};
        };
    }

    /**
     * A topic that carries messages of type T, resolved by the bus on first use and then kept:
     * publishing through it skips hashing the name and looking it up. It re-resolves by itself when
     * the bus's subscriptions change in a way that moves its cache entry, or when it is used with
     * another bus, so it may be kept for as long as is convenient. A handle is used by one thread at
     * a time, like the bus.
     */
    template<typename T>
    class Topic final {
    public:
        explicit Topic(const std::string_view name):
            _name(name) {}

        [[nodiscard]]
        std::string_view name() const noexcept {
            return _name.view();
        }

    private:
        template<typename...>
        friend class MessageBus;

        CString<> _name;
        mutable details::Resolution _resolved; // updated by a bus, through a const handle too
    };

    /// An endpoint that takes messages of type T, resolved on first use like a Topic. Sending through
    /// it skips the lookup, and a message of another type does not compile.
    template<typename T>
    class Endpoint final {
    public:
        explicit Endpoint(const std::string_view name):
            _name(name) {}

        [[nodiscard]]
        std::string_view name() const noexcept {
            return _name.view();
        }

    private:
        template<typename...>
        friend class MessageBus;

        CString<> _name;
        mutable details::Resolution _resolved;
    };
}
