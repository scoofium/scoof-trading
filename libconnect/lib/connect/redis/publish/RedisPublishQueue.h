#pragma once

#include <cstddef>
#include <memory>

#include "connect/redis/RedisClient.h"
#include "connect/redis/message/RedisRequest.h"
#include "connect/redis/publish/RedisPublishStats.h"
#include "output/report/Reporter.h"

namespace scoof::redis {
    // Sends what a publisher writes for a dashboard through a client, never waiting for it: a
    // request past `max_pending` unanswered is dropped and counted, as what a dashboard shows is
    // soon written again, and trading or recording must not slow for it. That requests are
    // dropped, and that they fail, are told to the reporter once each, until requests go and
    // succeed again, so that a Redis that is down does not fill the log.
    //
    // Use it on the client's loop's thread. The client and the reporter must outlive it, and
    // the reporter the client too: an answer that comes once the queue is gone is let be.
    class RedisPublishQueue final {
    public:
        RedisPublishQueue(const RedisClient& client, output::Reporter& reporter, std::size_t max_pending);

        ~RedisPublishQueue();

        RedisPublishQueue(const RedisPublishQueue&) = delete;
        RedisPublishQueue& operator=(const RedisPublishQueue&) = delete;

        // Sends `request`, unless `max_pending` are unanswered, when it is dropped.
        void send(RedisRequest request);

        [[nodiscard]]
        const RedisPublishStats& stats() const noexcept;

    private:
        struct Shared;

        const RedisClient& _client;
        std::size_t _max_pending;
        std::shared_ptr<Shared> _shared; // with the client's handlers, which may outlive the queue
    };
}
