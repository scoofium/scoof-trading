#include "connect/redis/publish/RedisPublishQueue.h"

#include <utility>

#include "connect/redis/message/RedisReply.h"
#include "connect/redis/message/RedisResult.h"

namespace scoof::redis {
    // What the client's handlers share with the queue. They may run after it is gone, until the
    // client is, so they hold this and do nothing once `alive` is false.
    struct RedisPublishQueue::Shared final {
        output::Reporter* reporter;
        RedisPublishStats stats{};
        std::size_t pending = 0;
        bool failing = false;  // told the reporter of a failure, and not yet of a success since
        bool dropping = false; // told the reporter that requests are dropped, and not yet that one went
        bool alive = true;

        void answered(const RedisResult& result) {
            pending -= 1;
            if (!alive) {
                return;
            }
            // A command the server refused, such as one on a key of another type.
            const RedisReply* refused = nullptr;
            for (std::size_t i = 0; result && i < result->size() && refused == nullptr; ++i) {
                if ((*result)[i].is_error()) {
                    refused = &(*result)[i];
                }
            }
            if (result && refused == nullptr) {
                if (failing) {
                    failing = false;
                    reporter->info("redis: publishing again");
                }
                return;
            }
            stats.failed += 1;
            if (failing) {
                return;
            }
            failing = true;
            if (!result) {
                reporter->error("redis: publishing failed: {}{}", result.error().error.message(), result.error().detail.empty() ? "" : ": " + result.error().detail);
            } else {
                // An error reply's value is the server's own words.
                reporter->error("redis: a command was refused: {}", refused->root().value);
            }
        }
    };

    RedisPublishQueue::RedisPublishQueue(const RedisClient& client, output::Reporter& reporter, const std::size_t max_pending):
        _client(client),
        _max_pending(max_pending),
        _shared(std::make_shared<Shared>(Shared{.reporter = &reporter})) {}

    RedisPublishQueue::~RedisPublishQueue() {
        _shared->alive = false;
    }

    void RedisPublishQueue::send(RedisRequest request) {
        Shared& shared = *_shared;
        if (shared.pending >= _max_pending) {
            shared.stats.dropped += 1;
            if (!shared.dropping) {
                shared.dropping = true;
                shared.reporter->error("redis: {} requests unanswered; dropping what comes until they are", shared.pending);
            }
            return;
        }
        if (shared.dropping) {
            shared.dropping = false;
            shared.reporter->info("redis: sending again, {} requests dropped so far", shared.stats.dropped);
        }
        shared.pending += 1;
        shared.stats.sent += 1;
        _client.execute(std::move(request), [shared = _shared](const RedisResult& result) { shared->answered(result); });
    }

    const RedisPublishStats& RedisPublishQueue::stats() const noexcept {
        return _shared->stats;
    }
}
