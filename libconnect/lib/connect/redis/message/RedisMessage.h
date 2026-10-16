#pragma once

#include <string_view>

namespace scoof::redis {
    // A message published on a channel the client is subscribed to. It views the buffer it was
    // read into, so it is valid only during the call it is given to: copy what is kept.
    struct RedisMessage final {
        std::string_view channel;
        std::string_view payload;
        // The pattern of PSUBSCRIBE the channel matched; empty for one subscribed to by name.
        std::string_view pattern{};
    };
}
