#pragma once

#include <cstdint>
#include <string>

namespace core::crypto {
    std::string base64_encode(const unsigned char* input, int length);

    std::string hex_encode(const unsigned char* input, int length);

    std::uint8_t* hmac_sha256(const std::string& message, std::string_view secret_key);
}
