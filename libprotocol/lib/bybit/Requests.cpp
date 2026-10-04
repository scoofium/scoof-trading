#include "Requests.h"

#include <format>
#include <iterator>

#include "common/Hmac.h"
#include "common/JsonText.h"

namespace scoof::bybit {
    namespace {
        void begin_request(std::string& out, const std::string_view op, const std::string_view req_id) {
            out.push_back('{');
            if (!req_id.empty()) {
                out += "\"req_id\":";
                protocol::append_json_string(out, req_id);
                out.push_back(',');
            }
            out += "\"op\":";
            protocol::append_json_string(out, op);
        }
    }

    std::string details::op_request(const std::string_view op, const std::span<const std::string_view> args, const std::string_view req_id) {
        std::string out;
        begin_request(out, op, req_id);
        if (!args.empty()) {
            out += ",\"args\":[";
            for (std::size_t i = 0; i < args.size(); ++i) {
                if (i != 0) {
                    out.push_back(',');
                }
                protocol::append_json_string(out, args[i]);
            }
            out.push_back(']');
        }
        out.push_back('}');
        return out;
    }

    std::string ping(const std::string_view req_id) {
        return details::op_request("ping", {}, req_id);
    }

    std::string auth_signature(const std::string_view api_secret, const std::chrono::milliseconds expires) {
        return protocol::hmac_sha256_hex(api_secret, std::format("GET/realtime{}", expires.count()));
    }

    std::string auth(const std::string_view api_key, const std::string_view api_secret, const std::chrono::milliseconds expires, const std::string_view req_id) {
        // The expiry is a number, unlike the other arguments.
        std::string out;
        begin_request(out, "auth", req_id);
        out += ",\"args\":[";
        protocol::append_json_string(out, api_key);
        std::format_to(std::back_inserter(out), ",{},", expires.count());
        protocol::append_json_string(out, auth_signature(api_secret, expires));
        out += "]}";
        return out;
    }
}
