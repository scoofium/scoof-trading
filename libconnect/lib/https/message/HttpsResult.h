#pragma once

#include <expected>

#include "https/error/HttpsFailure.h"
#include "https/message/HttpsResponse.h"

namespace scoof::https {
    // The response to a request, or why there is none.
    using HttpsResult = std::expected<HttpsResponse, HttpsFailure>;
}
