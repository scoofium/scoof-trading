#include "Crypto.h"

#include <iomanip>
#include <ios>
#include <openssl/evp.h>
#include <openssl/hmac.h>

namespace core::crypto {
    std::string hex_encode(const unsigned char *input, const std::size_t length) {
        std::ostringstream result;
        for (size_t i{}; i < length; i++) {
            result << std::hex << std::setw(2) << std::setfill('0') << static_cast<int>(input[i]);
        }

        return result.str();
    }

    uint8_t * hmac_sha256(const std::string &message, const std::string_view secret_key) {
        return HMAC(EVP_sha256(), secret_key.data(), static_cast<int>(secret_key.size()),
                                    reinterpret_cast<const uint8_t*>(message.data()), message.size(),
                                    nullptr, nullptr);
    }
}
