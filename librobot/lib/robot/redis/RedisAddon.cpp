#include "robot/redis/RedisAddon.h"

#include <memory>
#include <string_view>
#include <utility>

#include "connect/redis/RedisClient.h"
#include "robot/redis/RedisPublisher.h"

namespace scoof::robot {
    namespace {
        // The client first, so that the publisher, which sends through it, goes before it.
        class RedisAddon final: public RobotAddon {
        public:
            RedisAddon(redis::RedisClient client, Node& node, Reporter& reporter, RedisPublisherConfig config):
                _client(std::move(client)),
                _publisher(node, _client, reporter, std::move(config)) {}

        private:
            redis::RedisClient _client;
            RedisPublisher _publisher;
        };
    }

    RobotAddonFactory redis_addon(const io::IOContext& context, redis::RedisEndpoint endpoint, redis::RedisOptions options, RedisPublisherConfig config) {
        return [&context, endpoint = std::move(endpoint), options = std::move(options), config = std::move(config)](Node& node, Reporter& reporter) -> std::unique_ptr<RobotAddon> {
            redis::RedisOptions with_log = options;
            if (!with_log.log) {
                with_log.log = [&reporter](const std::string_view line) { reporter.detail("redis: {}", line); };
            }
            auto client = redis::RedisClient::create(context, endpoint, std::move(with_log));
            if (!client) {
                reporter.error("error: no Redis client of {}:{}: {}", endpoint.host, endpoint.port, client.error().message());
                return nullptr;
            }
            reporter.info("publishing to Redis at {}:{}, under {}:", endpoint.host, endpoint.port, config.prefix);
            return std::make_unique<RedisAddon>(std::move(*client), node, reporter, config);
        };
    }
}
