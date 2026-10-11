#pragma once

#include <chrono>
#include <string>

#include "adapter/common/ApiCredentials.h"
#include "connect/https/message/HttpMethod.h"
#include "connect/https/message/HttpsRequest.h"

namespace scoof::adapter::okx {
    // A request to OKX's private REST API, `method` of `target`, a path and query, with `body`,
    // JSON or empty: signed with `credentials` at `time`, milliseconds since the epoch, in OKX's
    // OK-ACCESS-* headers, and sent to the demo (paper trading) when `demo`, which a demo key
    // needs. The secret itself is never sent. `time` should be now: OKX refuses a request more
    // than 30 seconds off its clock.
    [[nodiscard]]
    https::HttpsRequest signed_request(const ApiCredentials& credentials, bool demo, std::chrono::milliseconds time, https::HttpMethod method, std::string target,
                                       std::string body = {});
}
