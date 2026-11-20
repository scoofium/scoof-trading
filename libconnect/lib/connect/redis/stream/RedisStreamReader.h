#pragma once

#include <expected>
#include <memory>
#include <string>
#include <string_view>
#include <system_error>

#include "connect/io/IOContext.h"
#include "connect/redis/RedisEndpoint.h"
#include "connect/redis/RedisOptions.h"
#include "connect/redis/stream/RedisStreamCallbacks.h"
#include "connect/redis/stream/RedisStreamReaderOptions.h"

namespace scoof::redis {
    // Reads a Redis stream from where it is told to start, its whole history by default, and
    // then follows it, handing on each entry once, in order: the history in pages of XRANGE,
    // then what is added by XREAD with BLOCK. It remembers the last entry handed on, so that a
    // read that failed, e.g. as the connection was lost, is tried again from there.
    //
    // It has a RedisClient of its own, as a blocked XREAD holds up whatever is sent after it on
    // the same connection; write to the stream (XADD) with another.
    //
    // Callbacks run on the IOContext's thread. Destroy it, as the client, on that thread or
    // while no thread runs the context; no callback is called afterwards, and destroying it
    // from inside one of its callbacks is allowed.
    class RedisStreamReader final {
    public:
        ~RedisStreamReader();

        RedisStreamReader(RedisStreamReader&&) noexcept;
        RedisStreamReader& operator=(RedisStreamReader&&) noexcept;
        RedisStreamReader(const RedisStreamReader&) = delete;
        RedisStreamReader& operator=(const RedisStreamReader&) = delete;

        // Connects and starts reading the stream at `key`. The client's request timeout is
        // lengthened by the read's block, and its health checks made no more frequent than the
        // block, so that waiting for entries is neither a timeout nor a dead connection.
        //
        // Returns an error when the client cannot be created; see RedisClient::create().
        [[nodiscard]]
        static std::expected<RedisStreamReader, std::error_code> create(const io::IOContext& context, RedisEndpoint endpoint, RedisOptions options, std::string key, RedisStreamReaderOptions reader, RedisStreamCallbacks callbacks);

        // The ID of the last entry handed on, from which a later reader may carry on, or the one
        // it was to start after until there is one ("$" once that is known as an ID). On the
        // context's thread.
        [[nodiscard]]
        std::string_view last_id() const noexcept;

    private:
        struct State;

        explicit RedisStreamReader(std::unique_ptr<State> state) noexcept;

        std::unique_ptr<State> _state;
    };
}
