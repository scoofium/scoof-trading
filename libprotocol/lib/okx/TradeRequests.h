#pragma once

#include <chrono>
#include <optional>
#include <string>
#include <string_view>

#include "common/DecimalText.h"
#include "okx/enums/OrderType.h"
#include "okx/enums/Side.h"
#include "okx/enums/TargetCurrency.h"
#include "okx/enums/TradeMode.h"

namespace scoof::okx {
    // The REST API's trading requests, and how a request to its private endpoints is signed.
    // Each body goes with a POST to its path in Endpoints.h, signed with rest_signature(); the
    // answer is read by RestParser::order_acks().

    // A new order: POST /api/v5/trade/order. Sizes are OKX's: contracts for swaps and futures,
    // the base currency for spot, but the quote currency for a spot market buy unless
    // `target_currency` says otherwise.
    struct PlaceOrder final {
        std::string_view inst_id;
        TradeMode td_mode = TradeMode::Cash;
        std::string_view cl_ord_id{}; // up to 32 letters and digits; may be empty
        Side side = Side::Buy;
        OrderType ord_type = OrderType::Limit;
        protocol::Decimal size{0, 0};
        std::optional<protocol::Decimal> price{}; // every type but market and optimal_limit_ioc
        bool reduce_only = false;
        std::optional<TargetCurrency> target_currency{}; // spot market orders only
    };

    // New terms for an open order, those given: POST /api/v5/trade/amend-order. The new size is
    // the order's whole size, what has filled included.
    struct AmendOrder final {
        std::string_view inst_id;
        std::string_view cl_ord_id;
        std::optional<protocol::Decimal> new_size{};
        std::optional<protocol::Decimal> new_price{};
        std::string_view req_id{}; // comes back in the answer; may be empty
    };

    // POST /api/v5/trade/cancel-order.
    struct CancelOrder final {
        std::string_view inst_id;
        std::string_view cl_ord_id;
    };

    [[nodiscard]]
    std::string place_order_body(const PlaceOrder& order);

    [[nodiscard]]
    std::string amend_order_body(const AmendOrder& amend);

    [[nodiscard]]
    std::string cancel_order_body(const CancelOrder& cancel);

    // The OK-ACCESS-TIMESTAMP of a request made at `time`, in milliseconds since the epoch:
    // ISO 8601 in UTC to the millisecond, as "2020-12-08T09:08:57.715Z". OKX refuses a request
    // stamped more than 30 seconds off its own clock.
    [[nodiscard]]
    std::string rest_timestamp(std::chrono::milliseconds time);

    // The OK-ACCESS-SIGN of a request: HMAC-SHA256 of timestamp + method + request path +
    // body under the API secret, in base64. `method` is in capitals, as "POST"; the request
    // path takes the query with it, as "/api/v5/account/balance?ccy=BTC"; a GET has no body.
    [[nodiscard]]
    std::string rest_signature(std::string_view api_secret, std::string_view timestamp, std::string_view method, std::string_view request_path,
                               std::string_view body);
}
