#pragma once

#include <chrono>
#include <string>
#include <string_view>

#include "adapter/okx/protocol/trade/AmendOrder.h"
#include "adapter/okx/protocol/trade/CancelOrder.h"
#include "adapter/okx/protocol/trade/PlaceOrder.h"

namespace scoof::okx {
    // The REST API's trading requests, and how a request to its private endpoints is signed.
    // Each body goes with a POST to its path in Endpoints.h, signed with rest_signature(); the
    // answer is read by RestParser::order_acks().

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
