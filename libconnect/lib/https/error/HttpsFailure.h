#pragma once

#include <system_error>

#include "https/error/HttpsError.h"
#include "https/error/HttpsStage.h"

namespace scoof::https {
    // Why a request got no response.
    struct HttpsFailure final {
        // One of errc.
        std::error_code error{};
        // The underlying Asio, Beast or BoringSSL error, for logging; empty when there was none.
        std::error_code cause{};
        // The step the request was in when it failed.
        HttpsStage stage{HttpsStage::resolve};
    };
}
