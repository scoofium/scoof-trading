#pragma once

#include <string>
#include <system_error>

#include "connect/redis/error/RedisError.h"

namespace scoof::redis {
    // Why a request got no replies, or a reply no value.
    struct RedisFailure final {
        // One of errc.
        std::error_code error{};
        // The underlying Boost.Redis or Asio error, for logging; empty when there was none.
        std::error_code cause{};
        // The server's own words for errc::server_error; empty otherwise.
        std::string detail{};
    };
}
