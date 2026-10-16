#pragma once

#include <functional>
#include <span>

#include "connect/redis/error/RedisFailure.h"
#include "connect/redis/stream/RedisStreamEntry.h"

namespace scoof::redis {
    struct RedisStreamCallbacks final {
        // Entries, oldest first, each batch following the one before without a gap or a
        // repeat. The entries are only valid for the duration of the call.
        std::function<void(std::span<const RedisStreamEntry>)> on_entries{};
        // The history has been read: what follows are entries as they are added. Called once,
        // also when reading started at "$".
        std::function<void()> on_live{};
        // A read failed, e.g. timed out while the server could not be reached, or the key holds
        // no stream. It is tried again after RedisStreamReaderOptions::retry_wait, from where
        // it stopped.
        std::function<void(const RedisFailure&)> on_error{};
    };
}
