#pragma once

#include <cstddef>
#include <memory>
#include <vector>

#include "connect/redis/message/RedisNode.h"
#include "connect/redis/message/RedisReply.h"

namespace scoof::redis {
    // The replies to a request, one for each of its commands, in order. A command the server
    // refused has an error for its reply; the others' replies are unaffected.
    //
    // The nodes view the strings of the buffer the replies were read into, which this keeps,
    // so that nothing is copied. Moving keeps the replies and their nodes where they are;
    // copying is not allowed, as the copies would view the original's nodes.
    class RedisReplies final {
    public:
        RedisReplies() = default;

        // Replies of `nodes`, depth first: each node at depth 0 starts one. Attributes at depth
        // 0, data the server adds about the reply after them, are left out. `storage` keeps
        // whatever the nodes' values view; null when that is kept otherwise.
        RedisReplies(std::shared_ptr<const void> storage, std::vector<RedisNode> nodes);

        RedisReplies(RedisReplies&&) noexcept = default;
        RedisReplies& operator=(RedisReplies&&) noexcept = default;
        RedisReplies(const RedisReplies&) = delete;
        RedisReplies& operator=(const RedisReplies&) = delete;

        [[nodiscard]]
        std::size_t size() const noexcept {
            return _replies.size();
        }

        [[nodiscard]]
        bool empty() const noexcept {
            return _replies.empty();
        }

        [[nodiscard]]
        const RedisReply& operator[](const std::size_t index) const noexcept {
            return _replies[index];
        }

        [[nodiscard]]
        auto begin() const noexcept {
            return _replies.begin();
        }

        [[nodiscard]]
        auto end() const noexcept {
            return _replies.end();
        }

    private:
        std::shared_ptr<const void> _storage;
        std::vector<RedisNode> _nodes;
        std::vector<RedisReply> _replies; // views of _nodes
    };
}
