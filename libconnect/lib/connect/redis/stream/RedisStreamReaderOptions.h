#pragma once

#include <chrono>
#include <cstddef>
#include <string>

namespace scoof::redis {
    struct RedisStreamReaderOptions final {
        // Where to start: "0" for the whole stream, "$" for only the entries added from now
        // on, or the ID of the last entry handled before, to carry on after it.
        std::string after = "0";
        // The most entries asked for at a time, of the history and of the new ones.
        std::size_t count = 1000;
        // How long a read waits for new entries before it is sent again; not zero, which
        // would wait for ever, past the request's timeout.
        std::chrono::milliseconds block = std::chrono::seconds(1);
        // How long to wait after a read fails before trying it again.
        std::chrono::milliseconds retry_wait = std::chrono::seconds(1);
    };
}
