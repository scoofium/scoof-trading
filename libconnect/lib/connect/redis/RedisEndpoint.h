#pragma once

#include <string>

namespace scoof::redis {
    // The server a client connects to.
    struct RedisEndpoint final {
        std::string host = "localhost";
        std::string port = "6379";
    };
}
