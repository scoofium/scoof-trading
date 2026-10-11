#pragma once

#include <functional>

#include "connect/https/message/HttpsResult.h"

namespace scoof::https {
    class HttpsConnection;

    // Called with the response, or why there is none, and the connection to make more requests on.
    using HttpsHandler = std::move_only_function<void(HttpsResult, HttpsConnection)>;
}
