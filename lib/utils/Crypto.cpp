#include "Crypto.h"

#include <iomanip>
#include <ios>
#include <openssl/evp.h>
#include <openssl/hmac.h>

namespace core::crypto {
    std::string base64_encode(const unsigned char *input, const int length) {
        const auto encoded_length = ((length + 2) / 3) * 4;
        std::string encoded_str(encoded_length, '\0');

        const auto encoded_size = EVP_EncodeBlock(reinterpret_cast<unsigned char*>(&encoded_str[0]), input, length);
        encoded_str.resize(encoded_size);
        return encoded_str;
    }

    std::string hex_encode(const unsigned char *input, const int length) {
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
