#pragma once

#include <expected>
#include <functional>

#include "connect/redis/error/RedisFailure.h"
#include "connect/redis/message/RedisMessage.h"

namespace scoof::redis {
    // Called with each message published on the channels subscribed to, or with the server's
    // refusal of a subscription (errc::server_error, e.g. for a channel the user's ACL denies).
    using RedisMessageHandler = std::move_only_function<void(std::expected<RedisMessage, RedisFailure>)>;
}
