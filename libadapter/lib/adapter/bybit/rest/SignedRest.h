#pragma once

#include <chrono>
#include <string>

#include "adapter/common/ApiCredentials.h"
#include "connect/https/message/HttpMethod.h"
#include "connect/https/message/HttpsRequest.h"

namespace scoof::adapter::bybit {
    // A request to Bybit's private REST API, `method` of `target`, a path and query, with
    // `body`, JSON or empty: signed with `credentials` at `time`, milliseconds since the epoch,
    // in Bybit's X-BAPI-* headers. Bybit takes it for `recv_window` from `time`, and the secret
    // itself is never sent. The testnet and demo trading are other hosts, with keys of their
    // own: see rest_host().
    [[nodiscard]]
    https::HttpsRequest signed_request(const ApiCredentials& credentials, std::chrono::milliseconds time, std::chrono::milliseconds recv_window,
                                       https::HttpMethod method, std::string target, std::string body = {});
}
