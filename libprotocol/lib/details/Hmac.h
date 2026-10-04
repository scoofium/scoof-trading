#pragma once

#include <string>
#include <string_view>

namespace scoof::protocol::details {
    // HMAC-SHA256 of `message` under `key`, as 64 lowercase hex digits: how Bybit and Binance
    // sign requests with an API secret.
    [[nodiscard]]
    std::string hmac_sha256_hex(std::string_view key, std::string_view message);

    // The same, in base64 (44 characters): how OKX signs.
    [[nodiscard]]
    std::string hmac_sha256_base64(std::string_view key, std::string_view message);
}
