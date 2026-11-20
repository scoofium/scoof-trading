#include "adapter/okx/protocol/trade/TradeRequests.h"

#include <format>
#include <utility>

#include "adapter/common/protocol/details/Hmac.h"
#include "adapter/common/protocol/details/JsonWriter.h"

namespace scoof::okx {
    namespace {
        using protocol::details::JsonWriter;

        // OKX takes decimals as strings, as it sends them.
        JsonWriter& decimal_member(JsonWriter& json, const std::string_view name, const protocol::Decimal value) {
            return json.member(name, std::format("{}", value));
        }
    }

    std::string place_order_body(const PlaceOrder& order) {
        JsonWriter json;
        json.begin_object()
            .member("instId", order.inst_id)
            .member("tdMode", to_string(order.td_mode))
            .member_unless_empty("clOrdId", order.cl_ord_id)
            .member("side", to_string(order.side))
            .member("ordType", to_string(order.ord_type));
        decimal_member(json, "sz", order.size);
        if (order.price) {
            decimal_member(json, "px", *order.price);
        }
        if (order.reduce_only) {
            json.key("reduceOnly").boolean(true);
        }
        if (order.target_currency) {
            json.member("tgtCcy", to_string(*order.target_currency));
        }
        json.end_object();
        return std::move(json).take();
    }

    std::string amend_order_body(const AmendOrder& amend) {
        JsonWriter json;
        json.begin_object().member("instId", amend.inst_id).member("clOrdId", amend.cl_ord_id);
        if (amend.new_size) {
            decimal_member(json, "newSz", *amend.new_size);
        }
        if (amend.new_price) {
            decimal_member(json, "newPx", *amend.new_price);
        }
        json.member_unless_empty("reqId", amend.req_id).end_object();
        return std::move(json).take();
    }

    std::string cancel_order_body(const CancelOrder& cancel) {
        JsonWriter json;
        json.begin_object().member("instId", cancel.inst_id).member("clOrdId", cancel.cl_ord_id).end_object();
        return std::move(json).take();
    }

    std::string rest_timestamp(const std::chrono::milliseconds time) {
        return std::format("{:%FT%T}Z", std::chrono::sys_time<std::chrono::milliseconds>(time));
    }

    std::string rest_signature(const std::string_view api_secret, const std::string_view timestamp, const std::string_view method, const std::string_view request_path,
                               const std::string_view body) {
        std::string message;
        message.reserve(timestamp.size() + method.size() + request_path.size() + body.size());
        message.append(timestamp).append(method).append(request_path).append(body);
        return protocol::details::hmac_sha256_base64(api_secret, message);
    }
}
