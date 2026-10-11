#pragma once

#include <expected>

#include "connect/https/error/HttpsFailure.h"
#include "connect/https/message/HttpsResponse.h"

namespace scoof::https {
    // The response to a request, or why there is none.
    using HttpsResult = std::expected<HttpsResponse, HttpsFailure>;
}
