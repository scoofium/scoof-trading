#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <utility>

namespace scoof {
    using CorrelationId = std::uint64_t;
    using SubscriptionId = std::uint64_t;

    template <typename Message>
    using MessageHandler = std::function<void(const Message&)>;

    template <typename Message>
    class Subscription final {
    public:
        explicit Subscription(const SubscriptionId id, std::string pattern, MessageHandler<Message> handler, const int priority) noexcept:
            id(id),
            pattern(std::move(pattern)),
            handler(std::move(handler)),
            priority(priority) {}

        SubscriptionId id;
        std::string pattern;
        MessageHandler<Message> handler;
        int priority;
        bool active{true};
    };
}
