#pragma once

#include <expected>

#include "HttpsFailure.h"
#include "HttpsResponse.h"

namespace scoof::https {
    // The response to a request, or why there is none.
    using HttpsResult = std::expected<HttpsResponse, HttpsFailure>;
}
