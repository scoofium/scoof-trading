#include "adapter/okx/protocol/Requests.h"

#include <format>
#include <string>
#include <utility>

#include "adapter/common/protocol/details/Hmac.h"
#include "adapter/common/protocol/details/JsonWriter.h"

namespace scoof::okx {
    namespace {
        // {"id":...,"op":op, as every request starts, without the id if it is empty.
        protocol::details::JsonWriter begin_request(const std::string_view op, const std::string_view id) {
            protocol::details::JsonWriter json;
            json.begin_object().member_unless_empty("id", id).member("op", op);
            return json;
        }

        std::string channel_request(const std::string_view op, const std::span<const ChannelArg> channels, const std::string_view id) {
            protocol::details::JsonWriter json = begin_request(op, id);
            json.key("args").begin_array();
            for (const ChannelArg& arg: channels) {
                json.begin_object()
                    .member_unless_empty("channel", arg.channel)
                    .member_unless_empty("instType", arg.inst_type)
                    .member_unless_empty("instFamily", arg.inst_family)
                    .member_unless_empty("instId", arg.inst_id)
                    .end_object();
            }
            json.end_array().end_object();
            return std::move(json).take();
        }
    }

    std::string subscribe(const std::span<const ChannelArg> channels, const std::string_view id) {
        return channel_request("subscribe", channels, id);
    }

    std::string unsubscribe(const std::span<const ChannelArg> channels, const std::string_view id) {
        return channel_request("unsubscribe", channels, id);
    }

    std::string login_signature(const std::string_view api_secret, const std::chrono::seconds timestamp) {
        return protocol::details::hmac_sha256_base64(api_secret, std::format("{}GET/users/self/verify", timestamp.count()));
    }

    std::string login(const std::string_view api_key, const std::string_view api_secret, const std::string_view passphrase, const std::chrono::seconds timestamp, const std::string_view id) {
        protocol::details::JsonWriter json = begin_request("login", id);
        // The timestamp is a string here, unlike Bybit's expiry.
        json.key("args").begin_array().begin_object()
            .member("apiKey", api_key)
            .member("passphrase", passphrase)
            .member("timestamp", std::to_string(timestamp.count()))
            .member("sign", login_signature(api_secret, timestamp))
            .end_object().end_array().end_object();
        return std::move(json).take();
    }
}
