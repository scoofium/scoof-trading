#include "connect/redis/message/RedisReplies.h"

#include <span>
#include <utility>

namespace scoof::redis {
    RedisReplies::RedisReplies(std::shared_ptr<const void> storage, std::vector<RedisNode> nodes):
        _storage(std::move(storage)),
        _nodes(std::move(nodes)) {
        const std::span<const RedisNode> all(_nodes);
        std::size_t start = 0;
        while (start < all.size()) {
            std::size_t end = start + 1;
            while (end < all.size() && all[end].depth > 0) {
                ++end;
            }
            if (all[start].type != RedisType::attribute) {
                _replies.emplace_back(all.subspan(start, end - start));
            }
            start = end;
        }
    }
}
