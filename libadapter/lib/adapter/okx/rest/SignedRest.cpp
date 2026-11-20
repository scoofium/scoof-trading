#include "adapter/okx/rest/SignedRest.h"

#include <string_view>
#include <utility>

#include "adapter/okx/protocol/Endpoints.h"
#include "adapter/okx/protocol/trade/TradeRequests.h"

namespace scoof::adapter::okx {
    namespace api = scoof::okx;

    namespace {
        // The method as the signature spells it.
        std::string_view method_name(const https::HttpMethod method) noexcept {
            switch (method) {
                case https::HttpMethod::get:
                    return "GET";
                case https::HttpMethod::head:
                    return "HEAD";
                case https::HttpMethod::post:
                    return "POST";
                case https::HttpMethod::put:
                    return "PUT";
                case https::HttpMethod::patch:
                    return "PATCH";
                case https::HttpMethod::delete_:
                    return "DELETE";
            }
            return "GET";
        }
    }

    https::HttpsRequest signed_request(const ApiCredentials& credentials, const bool demo, const std::chrono::milliseconds time, const https::HttpMethod method,
                                       std::string target, std::string body) {
        std::string timestamp = api::rest_timestamp(time);
        std::string signature = api::rest_signature(credentials.secret, timestamp, method_name(method), target, body);

        https::HttpsRequest request{.method = method, .target = std::move(target), .body = std::move(body)};
        request.headers.reserve(demo ? 6 : 5);
        request.headers.push_back({"OK-ACCESS-KEY", credentials.key});
        request.headers.push_back({"OK-ACCESS-SIGN", std::move(signature)});
        request.headers.push_back({"OK-ACCESS-TIMESTAMP", std::move(timestamp)});
        request.headers.push_back({"OK-ACCESS-PASSPHRASE", credentials.passphrase});
        request.headers.push_back({"Content-Type", "application/json"});
        if (demo) {
            request.headers.push_back({std::string(api::DEMO_TRADING_HEADER), std::string(api::DEMO_TRADING_VALUE)});
        }
        return request;
    }
}
