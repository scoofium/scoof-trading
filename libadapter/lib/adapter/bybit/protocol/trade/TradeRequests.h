#pragma once

#include <chrono>
#include <string>
#include <string_view>

#include "adapter/bybit/protocol/trade/AmendOrder.h"
#include "adapter/bybit/protocol/trade/CancelOrder.h"
#include "adapter/bybit/protocol/trade/PlaceOrder.h"

namespace scoof::bybit {
    // The REST API's trading requests, and how a request to its private endpoints is signed.
    // Each body goes with a POST to its path in Endpoints.h, signed with rest_signature(); the
    // answer is read by RestParser::order_ack().

    [[nodiscard]]
    std::string place_order_body(const PlaceOrder& order);

    [[nodiscard]]
    std::string amend_order_body(const AmendOrder& amend);

    [[nodiscard]]
    std::string cancel_order_body(const CancelOrder& cancel);

    // How long after its timestamp Bybit takes a request, unless the request says otherwise.
    inline constexpr std::chrono::milliseconds DEFAULT_RECV_WINDOW{5000};

    // The X-BAPI-SIGN of a request made at `timestamp`, in milliseconds since the epoch:
    // HMAC-SHA256 of timestamp + API key + receive window + payload under the API secret, in
    // hex. The payload is a POST's JSON body, or a GET's query string, without its '?'.
    [[nodiscard]]
    std::string rest_signature(std::string_view api_key, std::string_view api_secret, std::chrono::milliseconds timestamp,
                               std::chrono::milliseconds recv_window, std::string_view payload);
}
