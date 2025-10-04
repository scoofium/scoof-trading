#pragma once

#include <string>
#include <openssl/evp.h>
#include <openssl/hmac.h>


namespace core::crypto {
    inline std::string base64_encode(const unsigned char* input, const int length) {
        const auto encoded_length = ((length + 2) / 3) * 4;
        std::string encoded_str(encoded_length, '\0');

        const auto encoded_size = EVP_EncodeBlock(reinterpret_cast<unsigned char*>(&encoded_str[0]), input, length);
        encoded_str.resize(encoded_size);
        return encoded_str;
    }

    inline uint8_t* hmac_sha256(const std::string& message, const std::string& secret_key) {
        uint8_t* hmac_digest = HMAC(EVP_sha256(),
                                    secret_key.c_str(), static_cast<int>(secret_key.size()),
                                    reinterpret_cast<const uint8_t*>(message.data()), message.size(),
                                    nullptr, nullptr);
        return hmac_digest;
    }

    inline std::string get_current_time_iso() {
        const auto current_time_sec = time(nullptr);
        const std::tm tm_time = *std::gmtime(&current_time_sec);
        std::stringstream ss;
        ss << std::put_time(&tm_time, "%Y-%m-%dT%H:%M:%SZ");
        return ss.str();
    }
}
