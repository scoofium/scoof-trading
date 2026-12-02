#pragma once

#include <chrono>
#include <string>
#include <string_view>

#include "adapter/binance/protocol/trade/ModifyOrder.h"
#include "adapter/binance/protocol/trade/OrderRef.h"
#include "adapter/binance/protocol/trade/PlaceOrder.h"

namespace scoof::binance {
    // The REST API's trading requests, as the parameters of a request to ORDER_PATH, and how a
    // request to its private endpoints is signed. Each goes signed by signed_query(), in the
    // query string, with a POST to place, a PUT to modify, a DELETE to cancel, or a GET to
    // look up; the answer, an order, is read by RestParser::order().
    [[nodiscard]]
    std::string place_order_query(const PlaceOrder& order);

    [[nodiscard]]
    std::string modify_order_query(const ModifyOrder& modify);

    // Of a cancel or a look-up.
    [[nodiscard]]
    std::string order_query(const OrderRef& order);

    // How long after its timestamp Binance takes a request, unless the request says otherwise:
    // its default, 5 seconds; at most 60.
    inline constexpr std::chrono::milliseconds DEFAULT_RECV_WINDOW{5000};

    // `query`, the parameters of a request, signed: with the time it was made at, `timestamp`,
    // in milliseconds since the epoch, and `recv_window`, then "signature", HMAC-SHA256 of what
    // goes before it under the API secret, in hex. The API key goes in the X-MBX-APIKEY header.
    [[nodiscard]]
    std::string signed_query(std::string_view query, std::string_view api_secret, std::chrono::milliseconds timestamp,
                             std::chrono::milliseconds recv_window = DEFAULT_RECV_WINDOW);
}
