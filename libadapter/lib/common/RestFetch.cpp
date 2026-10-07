#include "RestFetch.h"

#include <utility>

#include "https/HttpsConnection.h"

namespace scoof::adapter {
    RestFetch fetch_with(const https::HttpsClient& client) {
        return [&client](std::string target, FetchHandler handler) {
            client.request({.target = std::move(target)}, [handler = std::move(handler)](https::HttpsResult result, https::HttpsConnection) mutable {
                handler(std::move(result));
            });
        };
    }
}
