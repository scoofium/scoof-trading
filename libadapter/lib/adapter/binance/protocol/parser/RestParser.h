#pragma once

#include <expected>
#include <string_view>

#include "adapter/binance/protocol/RestResponse.h"
#include "adapter/binance/protocol/msg/AccountTrades.h"
#include "adapter/binance/protocol/msg/AggTrades.h"
#include "adapter/binance/protocol/msg/AssetBalances.h"
#include "adapter/binance/protocol/msg/BookSnapshot.h"
#include "adapter/binance/protocol/msg/ExchangeInfo.h"
#include "adapter/binance/protocol/msg/Incomes.h"
#include "adapter/binance/protocol/msg/KlineHistory.h"
#include "adapter/binance/protocol/msg/ListenKey.h"
#include "adapter/binance/protocol/msg/Order.h"
#include "adapter/binance/protocol/msg/Orders.h"
#include "adapter/binance/protocol/msg/PositionMode.h"
#include "adapter/binance/protocol/msg/PositionRisks.h"
#include "adapter/binance/protocol/msg/ServerTime.h"
#include "adapter/common/protocol/ParseBuffers.h"
#include "tools/protocol/ParseError.h"

namespace scoof::binance {
    using protocol::ParseErrc;
    using protocol::ParseError;

    // Reads the bodies of Binance's USDⓈ-M REST responses, one method per endpoint: what was
    // asked for, or Binance's refusal of the request, {"code":...,"msg":...}, which a body of any
    // of them may be, as Binance sends with a status of 4XX. Does no IO; feed it what the HTTP
    // client received.
    //
    // A parser keeps its buffers between calls, so reuse one rather than make one per response.
    // Not thread-safe; give each thread its own.
    class RestParser final {
    public:
        // Each result owns all its data; nothing refers to `json`.

        // GET /fapi/v1/exchangeInfo.
        [[nodiscard]]
        std::expected<RestResponse<ExchangeInfo>, ParseError> exchange_info(std::string_view json);

        // GET /fapi/v1/depth, see depth_target().
        [[nodiscard]]
        std::expected<RestResponse<BookSnapshot>, ParseError> depth(std::string_view json);

        // GET /fapi/v1/klines, see klines_target().
        [[nodiscard]]
        std::expected<RestResponse<KlineHistory>, ParseError> klines(std::string_view json);

        // GET /fapi/v1/aggTrades, see agg_trades_target().
        [[nodiscard]]
        std::expected<RestResponse<AggTrades>, ParseError> agg_trades(std::string_view json);

        // GET /fapi/v1/time.
        [[nodiscard]]
        std::expected<RestResponse<ServerTime>, ParseError> server_time(std::string_view json);

        // POST and PUT /fapi/v1/listenKey.
        [[nodiscard]]
        std::expected<RestResponse<ListenKey>, ParseError> listen_key(std::string_view json);

        // POST, PUT, DELETE and GET /fapi/v1/order, see TradeRequests.h.
        [[nodiscard]]
        std::expected<RestResponse<Order>, ParseError> order(std::string_view json);

        // GET /fapi/v1/openOrders.
        [[nodiscard]]
        std::expected<RestResponse<Orders>, ParseError> orders(std::string_view json);

        // GET /fapi/v3/positionRisk.
        [[nodiscard]]
        std::expected<RestResponse<PositionRisks>, ParseError> positions(std::string_view json);

        // GET /fapi/v3/balance.
        [[nodiscard]]
        std::expected<RestResponse<AssetBalances>, ParseError> balances(std::string_view json);

        // GET /fapi/v1/income.
        [[nodiscard]]
        std::expected<RestResponse<Incomes>, ParseError> incomes(std::string_view json);

        // GET /fapi/v1/userTrades, see user_trades_query().
        [[nodiscard]]
        std::expected<RestResponse<AccountTrades>, ParseError> account_trades(std::string_view json);

        // GET /fapi/v1/positionSide/dual.
        [[nodiscard]]
        std::expected<RestResponse<PositionMode>, ParseError> position_mode(std::string_view json);

    private:
        protocol::ParseBuffers _buffers;
    };
}
