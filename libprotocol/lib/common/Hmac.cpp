#include "Hmac.h"

#include <array>
#include <cstdint>

#include <openssl/hmac.h>
#include <openssl/sha.h>

namespace scoof::protocol {
    std::string hmac_sha256_hex(const std::string_view key, const std::string_view message) {
        std::array<std::uint8_t, SHA256_DIGEST_LENGTH> digest{};
        unsigned length = 0;
        HMAC(EVP_sha256(), key.data(), key.size(), reinterpret_cast<const std::uint8_t*>(message.data()), message.size(), digest.data(), &length);

        constexpr std::string_view HEX = "0123456789abcdef";
        std::string hex;
        hex.reserve(2 * length);
        for (unsigned i = 0; i < length; ++i) {
            hex.push_back(HEX[digest[i] >> 4]);
            hex.push_back(HEX[digest[i] & 0xf]);
        }
        return hex;
    }
}
