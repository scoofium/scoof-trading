#pragma once

#include <cstddef>
#include <string_view>

#include "connect/redis/message/RedisType.h"

namespace scoof::redis {
    // One node of a reply, which lists its nodes depth first: an aggregate is followed by its
    // elements, each one deeper than it.
    struct RedisNode final {
        RedisType type{RedisType::null};
        // The number of elements of an aggregate (of pairs, for a map); 0 for a simple value.
        std::size_t size{0};
        // 0 for the node a reply starts with.
        std::size_t depth{0};
        // The value of a simple one, as the server sent it; empty for an aggregate. It views
        // the storage of the RedisReplies it came in.
        std::string_view value{};
    };
}
