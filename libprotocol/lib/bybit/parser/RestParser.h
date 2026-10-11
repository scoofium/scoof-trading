#pragma once

#include <expected>
#include <string_view>

#include "bybit/RestResponse.h"
#include "bybit/msg/ExecutionsPage.h"
#include "bybit/msg/InstrumentInfo.h"
#include "bybit/msg/InstrumentsPage.h"
#include "bybit/msg/KlineHistory.h"
#include "bybit/msg/OrderAck.h"
#include "bybit/msg/OrdersPage.h"
#include "bybit/msg/PositionsPage.h"
#include "bybit/msg/RecentTrades.h"
#include "bybit/msg/ServerTime.h"
#include "common/ParseBuffers.h"
#include "common/ParseError.h"

namespace scoof::bybit {
    using protocol::ParseErrc;
    using protocol::ParseError;

    // Reads the bodies of Bybit's V5 REST responses, one method per endpoint. Does no IO; feed it
    // what the HTTP client received.
    //
    // A parser keeps its buffers between calls, so reuse one rather than make one per response.
    // Not thread-safe; give each thread its own.
    class RestParser final {
    public:
        // Each result owns all its data; nothing refers to `json`.

        // GET /v5/market/instruments-info, see instruments_info_target().
        [[nodiscard]]
        std::expected<RestResponse<InstrumentsPage>, ParseError> instruments(std::string_view json);

        // GET /v5/market/kline, see kline_target().
        [[nodiscard]]
        std::expected<RestResponse<KlineHistory>, ParseError> kline_history(std::string_view json);

        // GET /v5/market/recent-trade, see recent_trade_target().
        [[nodiscard]]
        std::expected<RestResponse<RecentTrades>, ParseError> recent_trades(std::string_view json);

        // GET /v5/market/time, see SERVER_TIME_TARGET.
        [[nodiscard]]
        std::expected<RestResponse<ServerTime>, ParseError> server_time(std::string_view json);

        // POST /v5/order/create, /amend and /cancel, see TradeRequests.h. A request Bybit
        // refused has a non-zero ret_code, which ret_msg explains; its time is when Bybit
        // answered.
        [[nodiscard]]
        std::expected<RestResponse<OrderAck>, ParseError> order_ack(std::string_view json);

        // GET /v5/order/realtime and /v5/order/history, see open_orders_target(), order_target()
        // and order_history_target(): a page of orders, each with the page's category.
        [[nodiscard]]
        std::expected<RestResponse<OrdersPage>, ParseError> orders(std::string_view json);

        // GET /v5/execution/list, see executions_target().
        [[nodiscard]]
        std::expected<RestResponse<ExecutionsPage>, ParseError> executions(std::string_view json);

        // GET /v5/position/list, see positions_target().
        [[nodiscard]]
        std::expected<RestResponse<PositionsPage>, ParseError> positions(std::string_view json);

    private:
        protocol::ParseBuffers _buffers;
    };
}
