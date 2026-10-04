#pragma once

#include <expected>
#include <memory>
#include <string_view>

#include "common/ParseError.h"
#include "okx/msg/Message.h"

namespace scoof::okx {
    using protocol::ParseErrc;
    using protocol::ParseError;

    // Reads the text frames of OKX's V5 public, business and private WebSocket streams into
    // Messages: pushes of the channels in Message.h, the events that answer subscribe,
    // unsubscribe and login or give notice, and the "pong" that answers "ping". Does no IO; feed
    // it what the socket received.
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

        // The message `text` holds. The result owns all its data; nothing refers to `text`.
        [[nodiscard]]
        std::expected<Message, ParseError> parse(std::string_view text);

    private:
        struct Impl;
        std::unique_ptr<Impl> _impl;
    };
}
