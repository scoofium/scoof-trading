#pragma once

#include <chrono>
#include <optional>
#include <string>
#include <string_view>

#include "bybit/enums/Category.h"
#include "bybit/enums/MarketUnit.h"
#include "bybit/enums/OrderType.h"
#include "bybit/enums/Side.h"
#include "bybit/enums/TimeInForce.h"
#include "bybit/enums/TriggerDirection.h"
#include "common/DecimalText.h"

namespace scoof::bybit {
    // The REST API's trading requests, and how a request to its private endpoints is signed.
    // Each body goes with a POST to its path in Endpoints.h, signed with rest_signature(); the
    // answer is read by RestParser::order_ack().

    // A new order: POST /v5/order/create. Quantities are Bybit's: the base coin for spot and
    // linear contracts, contracts (the quote coin) for inverse ones, but the quote coin for a
    // spot market buy unless `market_unit` says otherwise. A conditional order has a trigger
    // price and, for linear and inverse contracts, a trigger direction.
    struct PlaceOrder final {
        Category category = Category::Linear;
        std::string_view symbol;
        Side side = Side::Buy;
        OrderType order_type = OrderType::Limit;
        protocol::Decimal qty{0, 0};
        std::optional<protocol::Decimal> price{}; // limit orders
        std::optional<TriggerDirection> trigger_direction{};
        std::optional<protocol::Decimal> trigger_price{};
        std::optional<TimeInForce> time_in_force{}; // Bybit's default: GTC, but IOC for market orders
        std::string_view order_link_id{};            // up to 36 letters, digits, '-' and '_'; may be empty
        bool reduce_only = false;
        std::optional<MarketUnit> market_unit{}; // spot market orders only
    };

    // New terms for an open order, those given: POST /v5/order/amend. The new qty is the order's
    // whole, what has filled included.
    struct AmendOrder final {
        Category category = Category::Linear;
        std::string_view symbol;
        std::string_view order_link_id;
        std::optional<protocol::Decimal> qty{};
        std::optional<protocol::Decimal> price{};
        std::optional<protocol::Decimal> trigger_price{};
    };

    // POST /v5/order/cancel, of the order of `order_link_id`, or of `order_id`, Bybit's, for one
    // placed without a link id.
    struct CancelOrder final {
        Category category = Category::Linear;
        std::string_view symbol;
        std::string_view order_link_id{};
        std::string_view order_id{};
    };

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
