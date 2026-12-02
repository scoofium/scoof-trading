#include "adapter/binance/rest/SignedRest.h"

#include <format>
#include <string>

#include "adapter/binance/protocol/trade/TradeRequests.h"

namespace scoof::adapter::binance {
    https::HttpsRequest signed_request(const ApiCredentials& credentials, const std::chrono::milliseconds time, const std::chrono::milliseconds recv_window,
                                       const https::HttpMethod method, const std::string_view path, const std::string_view query) {
        https::HttpsRequest request = keyed_request(credentials, method, path);
        request.target = std::format("{}?{}", path, scoof::binance::signed_query(query, credentials.secret, time, recv_window));
        return request;
    }

    https::HttpsRequest keyed_request(const ApiCredentials& credentials, const https::HttpMethod method, const std::string_view path) {
        https::HttpsRequest request{.method = method, .target = std::string(path)};
        request.headers.push_back({"X-MBX-APIKEY", credentials.key});
        return request;
    }
}
