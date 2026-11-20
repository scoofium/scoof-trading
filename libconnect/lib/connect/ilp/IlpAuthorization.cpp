#include "connect/ilp/IlpAuthorization.h"

#include <cstddef>
#include <cstdint>
#include <string_view>

#include <openssl/base64.h>

namespace scoof::ilp {
    namespace {
        [[nodiscard]]
        std::string base64(const std::string_view text) {
            std::size_t size = 0;
            static_cast<void>(EVP_EncodedLength(&size, text.size())); // false only past SIZE_MAX
            std::string encoded(size, '\0');
            const auto written = EVP_EncodeBlock(reinterpret_cast<std::uint8_t*>(encoded.data()), reinterpret_cast<const std::uint8_t*>(text.data()), text.size());
            encoded.resize(written); // without the terminating null EVP_EncodedLength counts
            return encoded;
        }
    }

    std::string ilp_authorization(const IlpOptions& options) {
        if (!options.token.empty()) {
            return "Bearer " + options.token;
        }
        if (!options.username.empty()) {
            return "Basic " + base64(options.username + ":" + options.password);
        }
        return {};
    }
}
