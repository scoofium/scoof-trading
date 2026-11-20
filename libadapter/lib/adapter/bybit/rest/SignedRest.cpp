#include "adapter/bybit/rest/SignedRest.h"

#include <string_view>
#include <utility>

#include "adapter/bybit/protocol/trade/TradeRequests.h"

namespace scoof::adapter::bybit {
    namespace api = scoof::bybit;

    https::HttpsRequest signed_request(const ApiCredentials& credentials, const std::chrono::milliseconds time, const std::chrono::milliseconds recv_window,
                                       const https::HttpMethod method, std::string target, std::string body) {
        // A GET signs its query string, without the '?'; the other methods their body.
        std::string_view payload = body;
        if (method == https::HttpMethod::get) {
            const std::size_t query = target.find('?');
            payload = query == std::string::npos ? std::string_view{} : std::string_view(target).substr(query + 1);
        }
        std::string signature = api::rest_signature(credentials.key, credentials.secret, time, recv_window, payload);

        https::HttpsRequest request{.method = method, .target = std::move(target), .body = std::move(body)};
        request.headers.reserve(5);
        request.headers.push_back({"X-BAPI-API-KEY", credentials.key});
        request.headers.push_back({"X-BAPI-TIMESTAMP", std::to_string(time.count())});
        request.headers.push_back({"X-BAPI-SIGN", std::move(signature)});
        request.headers.push_back({"X-BAPI-RECV-WINDOW", std::to_string(recv_window.count())});
        request.headers.push_back({"Content-Type", "application/json"});
        return request;
    }
}
