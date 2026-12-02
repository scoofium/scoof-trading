#pragma once

#include <chrono>
#include <string_view>

#include "adapter/common/ApiCredentials.h"
#include "connect/https/message/HttpMethod.h"
#include "connect/https/message/HttpsRequest.h"

namespace scoof::adapter::binance {
    // A request to Binance's private REST API, `method` of `path` with `query`, its parameters,
    // signed with `credentials` at `time`, milliseconds since the epoch: the parameters, the
    // timestamp and the signature go in the query string, whatever the method, as Binance takes
    // them so, and the API key in the X-MBX-APIKEY header. Binance takes it for `recv_window`
    // from `time`, and the secret itself is never sent. The testnet is another host, with keys
    // of its own: see rest_host().
    [[nodiscard]]
    https::HttpsRequest signed_request(const ApiCredentials& credentials, std::chrono::milliseconds time, std::chrono::milliseconds recv_window,
                                       https::HttpMethod method, std::string_view path, std::string_view query = {});

    // A request of `method` to `path`, with the API key alone, unsigned: what the user data
    // stream's key is made and kept alive with.
    [[nodiscard]]
    https::HttpsRequest keyed_request(const ApiCredentials& credentials, https::HttpMethod method, std::string_view path);
}
