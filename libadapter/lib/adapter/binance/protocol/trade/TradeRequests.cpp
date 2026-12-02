#include "adapter/binance/protocol/trade/TradeRequests.h"

#include <format>
#include <iterator>
#include <optional>

#include "adapter/common/protocol/details/Hmac.h"

namespace scoof::binance {
    namespace {
        // "&name=value", or "name=value" first. Values are names, numbers and client ids, which
        // need no escaping in a query.
        void add(std::string& query, const std::string_view name, const std::string_view value) {
            if (!query.empty()) {
                query.push_back('&');
            }
            query.append(name).push_back('=');
            query.append(value);
        }

        void add(std::string& query, const std::string_view name, const std::optional<protocol::Decimal> value) {
            if (value) {
                add(query, name, std::format("{}", *value));
            }
        }
    }

    std::string place_order_query(const PlaceOrder& order) {
        std::string query;
        add(query, "symbol", order.symbol);
        add(query, "side", to_string(order.side));
        add(query, "type", to_string(order.type));
        if (order.time_in_force) {
            add(query, "timeInForce", to_string(*order.time_in_force));
        }
        add(query, "quantity", std::optional(order.quantity));
        add(query, "price", order.price);
        add(query, "stopPrice", order.stop_price);
        if (order.reduce_only) {
            add(query, "reduceOnly", "true");
        }
        if (!order.new_client_order_id.empty()) {
            add(query, "newClientOrderId", order.new_client_order_id);
        }
        return query;
    }

    std::string modify_order_query(const ModifyOrder& modify) {
        std::string query;
        add(query, "symbol", modify.symbol);
        add(query, "origClientOrderId", modify.orig_client_order_id);
        add(query, "side", to_string(modify.side));
        add(query, "quantity", std::optional(modify.quantity));
        add(query, "price", std::optional(modify.price));
        return query;
    }

    std::string order_query(const OrderRef& order) {
        std::string query;
        add(query, "symbol", order.symbol);
        if (!order.orig_client_order_id.empty()) {
            add(query, "origClientOrderId", order.orig_client_order_id);
        } else if (order.order_id) {
            add(query, "orderId", std::to_string(*order.order_id));
        }
        return query;
    }

    std::string signed_query(const std::string_view query, const std::string_view api_secret, const std::chrono::milliseconds timestamp,
                             const std::chrono::milliseconds recv_window) {
        std::string signed_text(query);
        add(signed_text, "timestamp", std::to_string(timestamp.count()));
        add(signed_text, "recvWindow", std::to_string(recv_window.count()));
        const std::string signature = protocol::details::hmac_sha256_hex(api_secret, signed_text);
        add(signed_text, "signature", signature);
        return signed_text;
    }
}
