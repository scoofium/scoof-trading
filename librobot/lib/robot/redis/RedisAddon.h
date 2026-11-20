#pragma once

#include "connect/io/IOContext.h"
#include "connect/redis/RedisEndpoint.h"
#include "connect/redis/RedisOptions.h"
#include "robot/redis/RedisPublisherConfig.h"
#include "robot/setup/RobotAddon.h"

namespace scoof::robot {
    // The addon that publishes the robot's trading to Redis: a client of its own of `endpoint`,
    // on `context`, and a RedisPublisher on it, whose meta is what the run is, unless `config`
    // gives its own. The client says what its connection does to the
    // reporter, as details, unless `options` has a log of its own; the publisher says when
    // publishing fails. Makes none when the client cannot be made, as when TLS cannot be set up.
    // `context` must outlive the addon.
    [[nodiscard]]
    RobotAddonFactory redis_addon(const io::IOContext& context, redis::RedisEndpoint endpoint, redis::RedisOptions options, RedisPublisherConfig config);
}
