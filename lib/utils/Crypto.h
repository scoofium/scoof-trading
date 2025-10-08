#pragma once

#include <cstdint>
#include <string>

namespace core::crypto {
    std::string base64_encode(const unsigned char* input, int length);

    std::uint8_t* hmac_sha256(const std::string& message, const std::string& secret_key);
}
