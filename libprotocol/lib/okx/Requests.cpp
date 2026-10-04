#include "Requests.h"

#include <format>
#include <iterator>

#include "common/Hmac.h"
#include "common/JsonText.h"

namespace scoof::okx {
    namespace {
        void begin_request(std::string& out, const std::string_view op, const std::string_view id) {
            out.push_back('{');
            if (!id.empty()) {
                out += "\"id\":";
                protocol::append_json_string(out, id);
                out.push_back(',');
            }
            out += "\"op\":";
            protocol::append_json_string(out, op);
        }

        // One "key":"value" member, preceded by a comma unless it is the first.
        void append_member(std::string& out, bool& first, const std::string_view key, const std::string_view value) {
            if (value.empty()) {
                return;
            }
            if (!first) {
                out.push_back(',');
            }
            first = false;
            protocol::append_json_string(out, key);
            out.push_back(':');
            protocol::append_json_string(out, value);
        }

        std::string channel_request(const std::string_view op, const std::span<const ChannelArg> channels, const std::string_view id) {
            std::string out;
            begin_request(out, op, id);
            out += ",\"args\":[";
            for (std::size_t i = 0; i < channels.size(); ++i) {
                if (i != 0) {
                    out.push_back(',');
                }
                const ChannelArg& arg = channels[i];
                bool first = true;
                out.push_back('{');
                append_member(out, first, "channel", arg.channel);
                append_member(out, first, "instType", arg.inst_type);
                append_member(out, first, "instFamily", arg.inst_family);
                append_member(out, first, "instId", arg.inst_id);
                out.push_back('}');
            }
            out += "]}";
            return out;
        }
    }

    std::string subscribe(const std::span<const ChannelArg> channels, const std::string_view id) {
        return channel_request("subscribe", channels, id);
    }

    std::string unsubscribe(const std::span<const ChannelArg> channels, const std::string_view id) {
        return channel_request("unsubscribe", channels, id);
    }

    std::string login_signature(const std::string_view api_secret, const std::chrono::seconds timestamp) {
        return protocol::hmac_sha256_base64(api_secret, std::format("{}GET/users/self/verify", timestamp.count()));
    }

    std::string login(const std::string_view api_key, const std::string_view api_secret, const std::string_view passphrase, const std::chrono::seconds timestamp, const std::string_view id) {
        std::string out;
        begin_request(out, "login", id);
        out += ",\"args\":[{";
        bool first = true;
        append_member(out, first, "apiKey", api_key);
        append_member(out, first, "passphrase", passphrase);
        append_member(out, first, "timestamp", std::to_string(timestamp.count()));
        append_member(out, first, "sign", login_signature(api_secret, timestamp));
        out += "}]}";
        return out;
    }
}
