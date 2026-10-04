#pragma once

#include <expected>
#include <memory>
#include <string_view>

#include "bybit/msg/Message.h"
#include "common/ParseError.h"

namespace scoof::bybit {
    using protocol::ParseErrc;
    using protocol::ParseError;

    // Reads the text frames of Bybit's V5 public and private WebSocket streams into Messages:
    // pushes of the topics in Message.h, and the answers to subscribe, unsubscribe, auth
    // and ping. Does no IO; feed it what the socket received.
    //
    // A parser keeps its buffers between calls, so reuse one per connection rather than make
    // one per frame. Not thread-safe; give each thread its own.
    class WSParser final {
    public:
        WSParser();
        ~WSParser();

        WSParser(WSParser&&) noexcept;
        WSParser& operator=(WSParser&&) noexcept;

        WSParser(const WSParser&) = delete;
        WSParser& operator=(const WSParser&) = delete;

        // The message `json` holds. The result owns all its data; nothing refers to `json`.
        [[nodiscard]]
        std::expected<Message, ParseError> parse(std::string_view json);

    private:
        struct Impl;
        std::unique_ptr<Impl> _impl;
    };
}
