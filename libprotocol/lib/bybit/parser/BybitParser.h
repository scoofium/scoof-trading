#pragma once

#include <expected>
#include <memory>
#include <string>
#include <string_view>

#include "bybit/msg/BybitMessage.h"
#include "bybit/BybitParseError.h"

namespace scoof::bybit {
    // Reads the text frames of Bybit's V5 public and private WebSocket streams into Messages:
    // pushes of the topics in BybitMessage.h, and the answers to subscribe, unsubscribe, auth
    // and ping. Does no IO; feed it what the socket received.
    //
    // A parser keeps its buffers between calls, so reuse one per connection rather than make
    // one per frame. Not thread-safe; give each thread its own.
    class BybitParser final {
    public:
        BybitParser();
        ~BybitParser();

        BybitParser(BybitParser&&) noexcept;
        BybitParser& operator=(BybitParser&&) noexcept;

        BybitParser(const BybitParser&) = delete;
        BybitParser& operator=(const BybitParser&) = delete;

        // The message `json` holds. The result owns all its data; nothing refers to `json`.
        [[nodiscard]]
        std::expected<Message, ParseError> parse(std::string_view json);

    private:
        struct Impl;
        std::unique_ptr<Impl> _impl;
    };
}
