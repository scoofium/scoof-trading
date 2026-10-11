#include "adapter/common/rest/RestFetch.h"

#include <utility>

#include "connect/https/HttpsConnection.h"

namespace scoof::adapter {
    RestFetch fetch_with(const https::HttpsClient& client) {
        return [&client](std::string target, FetchHandler handler) {
            client.request({.target = std::move(target)}, [handler = std::move(handler)](https::HttpsResult result, https::HttpsConnection) mutable {
                handler(std::move(result));
            });
        };
    }

    RestSend send_with(const https::HttpsClient& client) {
        return [&client](https::HttpsRequest request, FetchHandler handler) {
            client.request(std::move(request), [handler = std::move(handler)](https::HttpsResult result, https::HttpsConnection) mutable {
                handler(std::move(result));
            });
        };
    }
}
