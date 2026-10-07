#pragma once

#include <expected>
#include <string_view>
#include <vector>

#include "common/ParseBuffers.h"
#include "common/ParseError.h"
#include "okx/RestResponse.h"
#include "okx/msg/Candle.h"
#include "okx/msg/InstrumentInfo.h"
#include "okx/msg/Trade.h"

namespace scoof::okx {
    using protocol::ParseErrc;
    using protocol::ParseError;

    // Reads the bodies of OKX's V5 REST responses, one method per endpoint. Does no IO; feed it
    // what the HTTP client received.
    //
    // A parser keeps its buffers between calls, so reuse one rather than make one per response.
    // Not thread-safe; give each thread its own.
    class RestParser final {
    public:
        // GET /api/v5/public/instruments, see instruments_target(). The result owns all its
        // data; nothing refers to `json`.
        [[nodiscard]]
        std::expected<RestResponse<std::vector<InstrumentInfo>>, ParseError> instruments(std::string_view json);

        // GET /api/v5/market/candles and /history-candles, see candles_target(): newest first.
        [[nodiscard]]
        std::expected<RestResponse<std::vector<Candle>>, ParseError> candles(std::string_view json);

        // GET /api/v5/market/trades, see trades_target(): newest first, each a single trade.
        [[nodiscard]]
        std::expected<RestResponse<std::vector<Trade>>, ParseError> trades(std::string_view json);

    private:
        protocol::ParseBuffers _buffers;
    };
}
