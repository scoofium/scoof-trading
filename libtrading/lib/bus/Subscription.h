#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <utility>

namespace scoof {
    using CorrelationId = std::uint64_t;

    template <typename Message>
    using MessageHandler = std::function<void(const Message&)>;

    template <typename Message>
    class Subscription final {
    public:
        explicit Subscription(std::string pattern, MessageHandler<Message> handler, const int priority) noexcept:
            pattern(std::move(pattern)),
            handler(std::move(handler)),
            priority(priority) {}

        std::string pattern;
        MessageHandler<Message> handler;
        int priority;
        bool active{true};
    };
}
