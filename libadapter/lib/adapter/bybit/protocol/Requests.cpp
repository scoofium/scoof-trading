#include "adapter/bybit/protocol/Requests.h"

#include <format>
#include <utility>

#include "adapter/common/protocol/details/Hmac.h"
#include "adapter/common/protocol/details/JsonWriter.h"

namespace scoof::bybit {
    namespace {
        // {"req_id":...,"op":op, as every request starts, without the req_id if it is empty.
        protocol::details::JsonWriter begin_request(const std::string_view op, const std::string_view req_id) {
            protocol::details::JsonWriter json;
            json.begin_object().member_unless_empty("req_id", req_id).member("op", op);
            return json;
        }
    }

    std::string details::op_request(const std::string_view op, const std::span<const std::string_view> args, const std::string_view req_id) {
        protocol::details::JsonWriter json = begin_request(op, req_id);
        if (!args.empty()) {
            json.key("args").begin_array();
            for (const std::string_view arg: args) {
                json.string(arg);
            }
            json.end_array();
        }
        json.end_object();
        return std::move(json).take();
    }

    std::string ping(const std::string_view req_id) {
        return details::op_request("ping", {}, req_id);
    }

    std::string auth_signature(const std::string_view api_secret, const std::chrono::milliseconds expires) {
        return protocol::details::hmac_sha256_hex(api_secret, std::format("GET/realtime{}", expires.count()));
    }

    std::string auth(const std::string_view api_key, const std::string_view api_secret, const std::chrono::milliseconds expires, const std::string_view req_id) {
        protocol::details::JsonWriter json = begin_request("auth", req_id);
        // The expiry is a number, unlike the other arguments.
        json.key("args").begin_array().string(api_key).number(expires.count()).string(auth_signature(api_secret, expires)).end_array();
        json.end_object();
        return std::move(json).take();
    }
}
