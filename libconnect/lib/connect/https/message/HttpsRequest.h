#pragma once

#include <string>
#include <vector>

#include "connect/https/message/HttpMethod.h"
#include "connect/https/message/HttpsHeader.h"

namespace scoof::https {
    struct HttpsRequest final {
        HttpMethod method = HttpMethod::get;
        // Path and query, e.g. "/api/v3/ticker/price?symbol=BTCUSDT".
        std::string target = "/";
        // Sent as given, after Host and User-Agent; a header named here replaces those two.
        // Content-Length is set from the body.
        std::vector<HttpsHeader> headers{};
        std::string body{};
    };
}
