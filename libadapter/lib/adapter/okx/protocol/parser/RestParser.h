#pragma once

#include <expected>
#include <string_view>
#include <vector>

#include "adapter/common/protocol/ParseBuffers.h"
#include "adapter/okx/protocol/RestResponse.h"
#include "adapter/okx/protocol/msg/Bill.h"
#include "adapter/okx/protocol/msg/Candle.h"
#include "adapter/okx/protocol/msg/InstrumentInfo.h"
#include "adapter/okx/protocol/msg/OrderAck.h"
#include "adapter/okx/protocol/msg/Trade.h"
#include "tools/protocol/ParseError.h"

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

        // GET /api/v5/account/bills, see bills_target(): newest first.
        [[nodiscard]]
        std::expected<RestResponse<std::vector<Bill>>, ParseError> bills(std::string_view json);

        // POST /api/v5/trade/order, /amend-order and /cancel-order, see TradeRequests.h: an
        // answer per order. Unlike the other endpoints, a failed one keeps its data, as OKX
        // answers code 1 and says in each answer's s_code and s_msg why it failed; a request
        // refused as a whole, as for a bad signature, has none.
        [[nodiscard]]
        std::expected<RestResponse<std::vector<OrderAck>>, ParseError> order_acks(std::string_view json);

    private:
        protocol::ParseBuffers _buffers;
    };
}
