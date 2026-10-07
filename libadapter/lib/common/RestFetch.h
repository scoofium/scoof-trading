#pragma once

#include <functional>
#include <string>

#include "https/HttpsClient.h"
#include "https/HttpsResult.h"

namespace scoof::adapter {
    // Called once with the response to a GET, or why there is none.
    using FetchHandler = std::move_only_function<void(https::HttpsResult)>;

    // GETs `target`, a path and query, from a venue's REST host, calling `handler` on the loop's
    // thread. What the adapters' REST loaders fetch through, so that tests can answer them
    // without a server.
    using RestFetch = std::function<void(std::string target, FetchHandler handler)>;

    // A RestFetch over `client`, which must outlive it.
    [[nodiscard]]
    RestFetch fetch_with(const https::HttpsClient& client);
}
