#pragma once

#include <expected>
#include <string_view>

#include "adapter/common/protocol/ParseBuffers.h"
#include "adapter/okx/protocol/msg/Message.h"
#include "tools/protocol/ParseError.h"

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
        // The message `text` holds. The result owns all its data; nothing refers to `text`.
        [[nodiscard]]
        std::expected<Message, ParseError> parse(std::string_view text);

    private:
        protocol::ParseBuffers _buffers;
    };
}
