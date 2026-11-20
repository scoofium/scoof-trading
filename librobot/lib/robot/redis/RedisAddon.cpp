#include "robot/redis/RedisAddon.h"

#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "connect/redis/RedisClient.h"
#include "robot/redis/RedisPublisher.h"

namespace scoof::robot {
    namespace {
        // The client first, so that the publisher, which sends through it, goes before it.
        class RedisAddon final: public RobotAddon {
        public:
            RedisAddon(redis::RedisClient client, Node& node, output::Reporter& reporter, RedisPublisherConfig config):
                _client(std::move(client)),
                _publisher(node, _client, reporter, std::move(config)) {}

        private:
            redis::RedisClient _client;
            RedisPublisher _publisher;
        };

        // What `run` is, for `<prefix>:meta`: the strategy and each of its parameters, prefixed
        // "param.", where it trades, and when it started, in milliseconds since the epoch.
        std::vector<std::pair<std::string, std::string>> meta_of(const RobotRun& run) {
            std::string instruments;
            for (const InstrumentId& instrument: run.plan.instruments) {
                instruments += instruments.empty() ? "" : ",";
                instruments += instrument.value();
            }
            std::vector<std::pair<std::string, std::string>> meta{
                {"strategy", std::string(run.plan.strategy->name)},
                {"instruments", std::move(instruments)},
                {"venue", std::string(run.venue)},
                {"environment", std::string(run.environment)},
                {"started", std::to_string(run.started.count())},
            };
            for (const auto& [name, value]: run.plan.params.given()) {
                meta.emplace_back("param." + name, value);
            }
            return meta;
        }
    }

    RobotAddonFactory redis_addon(const io::IOContext& context, redis::RedisEndpoint endpoint, redis::RedisOptions options, RedisPublisherConfig config) {
        return [&context, endpoint = std::move(endpoint), options = std::move(options), config = std::move(config)](Node& node, const RobotRun& run,
                                                                                                                    output::Reporter& reporter) -> std::unique_ptr<RobotAddon> {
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
            RedisPublisherConfig with_meta = config;
            if (with_meta.meta.empty()) {
                with_meta.meta = meta_of(run);
            }
            return std::make_unique<RedisAddon>(std::move(*client), node, reporter, std::move(with_meta));
        };
    }
}
