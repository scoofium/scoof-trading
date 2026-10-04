#pragma once

#include <string>
#include <vector>

namespace scoof::bybit {
    // The answer to a request: "subscribe", "unsubscribe", "auth", or "ping" (public pong) and
    // "pong" (private pong). A private pong has no `success`, and carries the server time in
    // milliseconds in `args`.
    struct OpResponse final {
        std::string op;
        bool success = true;
        std::string ret_msg;
        std::string req_id;
        std::string conn_id;
        std::vector<std::string> args;
    };
}
