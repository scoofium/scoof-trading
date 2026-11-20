#include "adapter/common/protocol/details/Hmac.h"

#include <array>
#include <cstdint>
#include <new>

#include <openssl/base64.h>
#include <openssl/hmac.h>
#include <openssl/sha.h>

namespace scoof::protocol::details {
    namespace {
        using Digest = std::array<std::uint8_t, SHA256_DIGEST_LENGTH>;

        Digest hmac_sha256(const std::string_view key, const std::string_view message) {
            Digest digest{};
            unsigned length = 0;
            if (HMAC(EVP_sha256(), key.data(), key.size(), reinterpret_cast<const std::uint8_t*>(message.data()), message.size(), digest.data(), &length) == nullptr) {
                // Only on allocation failure; an empty signature would fail later, and less clearly.
                throw std::bad_alloc();
            }
            return digest;
        }
    }

    std::string hmac_sha256_hex(const std::string_view key, const std::string_view message) {
        const Digest digest = hmac_sha256(key, message);
        constexpr std::string_view HEX = "0123456789abcdef";
        std::string hex;
        hex.reserve(2 * digest.size());
        for (const std::uint8_t byte: digest) {
            hex.push_back(HEX[byte >> 4]);
            hex.push_back(HEX[byte & 0xf]);
        }
        return hex;
    }

    std::string hmac_sha256_base64(const std::string_view key, const std::string_view message) {
        const Digest digest = hmac_sha256(key, message);
        std::size_t length = 0;
        EVP_EncodedLength(&length, digest.size()); // with the terminating NUL
        std::string encoded(length, '\0');
        encoded.resize(EVP_EncodeBlock(reinterpret_cast<std::uint8_t*>(encoded.data()), digest.data(), digest.size()));
        return encoded;
    }
}
