#pragma once

#include <string>
#include <string_view>

namespace scoof::protocol {
    // HMAC-SHA256 of `message` under `key`, as 64 lowercase hex digits: how exchanges sign
    // requests with an API secret.
    [[nodiscard]]
    std::string hmac_sha256_hex(std::string_view key, std::string_view message);
}
