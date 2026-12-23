#pragma once

#include <string>

namespace scoof::bybit {
    // The answer to a request: "subscribe", "unsubscribe", "auth", or "ping" (public pong) and
    // "pong" (private pong). A private pong has no `success`.
    struct OpResponse final {
        std::string op;
        bool success = true;
        std::string ret_msg;
        std::string req_id;
    };
}
