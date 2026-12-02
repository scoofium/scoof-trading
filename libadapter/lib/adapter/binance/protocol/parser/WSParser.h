#pragma once

#include <expected>
#include <string_view>

#include "adapter/binance/protocol/msg/Message.h"
#include "adapter/common/protocol/ParseBuffers.h"
#include "tools/protocol/ParseError.h"

namespace scoof::binance {
    using protocol::ParseErrc;
    using protocol::ParseError;

    // Reads the text frames of Binance's USDⓈ-M market streams and user data stream into
    // Messages: pushes by their event type "e", unwrapped or as a combined stream wraps them
    // ({"stream":...,"data":...}), and the answers to SUBSCRIBE and UNSUBSCRIBE. The user data
    // stream's events the adapter has no use for are OtherEvents. Does no IO; feed it what the
    // socket received.
    //
    // A parser keeps its buffers between calls, so reuse one per connection rather than make
    // one per frame. Not thread-safe; give each thread its own.
    class WSParser final {
    public:
        // The message `json` holds. The result owns all its data; nothing refers to `json`.
        [[nodiscard]]
        std::expected<Message, ParseError> parse(std::string_view json);

    private:
        protocol::ParseBuffers _buffers;
    };
}
