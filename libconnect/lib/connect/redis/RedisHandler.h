#pragma once

#include <functional>

#include "connect/redis/message/RedisResult.h"

namespace scoof::redis {
    // Called with the replies to a request, or why there are none.
    using RedisHandler = std::move_only_function<void(RedisResult)>;
}
