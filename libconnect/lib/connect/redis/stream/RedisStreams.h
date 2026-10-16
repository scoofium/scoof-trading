#pragma once

#include <expected>
#include <string_view>
#include <vector>

#include "connect/redis/error/RedisFailure.h"
#include "connect/redis/message/RedisReply.h"
#include "connect/redis/stream/RedisStreamEntry.h"

// Reading the replies of the stream commands. The entries view the RedisReplies they were read
// from, which must outlive them.
namespace scoof::redis {
    // The entries of a reply of XRANGE or XREVRANGE, in the order given.
    [[nodiscard]]
    std::expected<std::vector<RedisStreamEntry>, RedisFailure> range_entries(const RedisReply& reply);

    // The entries of the stream `key` in a reply of XREAD or XREADGROUP: a map of each stream
    // read to its entries (an array of [key, entries] pairs before RESP3). None for null, the
    // answer of a BLOCK that ran out, or when `key` is not in the reply.
    [[nodiscard]]
    std::expected<std::vector<RedisStreamEntry>, RedisFailure> read_entries(const RedisReply& reply, std::string_view key);
}
