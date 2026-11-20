#include "adapter/bybit/protocol/trade/TradeRequests.h"

#include <cstdint>
#include <format>
#include <utility>

#include "adapter/common/protocol/details/Hmac.h"
#include "adapter/common/protocol/details/JsonWriter.h"

namespace scoof::bybit {
    namespace {
        using protocol::details::JsonWriter;

        // Bybit takes decimals as strings, as it sends them.
        void decimal_member(JsonWriter& json, const std::string_view name, const std::optional<protocol::Decimal> value) {
            if (value) {
                json.member(name, std::format("{}", *value));
            }
        }

        // {"category":...,"symbol":..., as every trading request starts.
        JsonWriter begin_request(const Category category, const std::string_view symbol) {
            JsonWriter json;
            json.begin_object().member("category", to_string(category)).member("symbol", symbol);
            return json;
        }
    }

    std::string place_order_body(const PlaceOrder& order) {
        JsonWriter json = begin_request(order.category, order.symbol);
        json.member("side", to_string(order.side)).member("orderType", to_string(order.order_type));
        decimal_member(json, "qty", order.qty);
        decimal_member(json, "price", order.price);
        if (order.trigger_direction) {
            json.key("triggerDirection").number(static_cast<std::int64_t>(*order.trigger_direction));
        }
        decimal_member(json, "triggerPrice", order.trigger_price);
        if (order.time_in_force) {
            json.member("timeInForce", to_string(*order.time_in_force));
        }
        json.member_unless_empty("orderLinkId", order.order_link_id);
        if (order.reduce_only) {
            json.key("reduceOnly").boolean(true);
        }
        if (order.market_unit) {
            json.member("marketUnit", to_string(*order.market_unit));
        }
        json.end_object();
        return std::move(json).take();
    }

    std::string amend_order_body(const AmendOrder& amend) {
        JsonWriter json = begin_request(amend.category, amend.symbol);
        json.member("orderLinkId", amend.order_link_id);
        decimal_member(json, "qty", amend.qty);
        decimal_member(json, "price", amend.price);
        decimal_member(json, "triggerPrice", amend.trigger_price);
        json.end_object();
        return std::move(json).take();
    }

    std::string cancel_order_body(const CancelOrder& cancel) {
        JsonWriter json = begin_request(cancel.category, cancel.symbol);
        json.member_unless_empty("orderId", cancel.order_id).member_unless_empty("orderLinkId", cancel.order_link_id).end_object();
        return std::move(json).take();
    }

    std::string rest_signature(const std::string_view api_key, const std::string_view api_secret, const std::chrono::milliseconds timestamp,
                               const std::chrono::milliseconds recv_window, const std::string_view payload) {
        return protocol::details::hmac_sha256_hex(api_secret, std::format("{}{}{}{}", timestamp.count(), api_key, recv_window.count(), payload));
    }
}
