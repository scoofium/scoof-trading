#pragma once

#include <expected>

#include "connect/redis/error/RedisFailure.h"
#include "connect/redis/message/RedisReplies.h"

namespace scoof::redis {
    // The replies to a request, or why there are none.
    using RedisResult = std::expected<RedisReplies, RedisFailure>;
}
