#include "connect/redis/error/RedisError.h"

#include <string>
#include <utility>

namespace scoof::redis {
    namespace {
        class Category final: public std::error_category {
        public:
            [[nodiscard]]
            const char* name() const noexcept override {
                return "scoof.redis";
            }

            [[nodiscard]]
            std::string message(const int value) const override {
                switch (static_cast<errc>(value)) {
                    case errc::timeout:                 return "timed out";
                    case errc::connection_lost:         return "connection lost before the replies arrived";
                    case errc::aborted:                 return "aborted before the replies arrived";
                    case errc::protocol_error:          return "invalid RESP3 reply";
                    case errc::server_error:            return "the server answered with an error";
                    case errc::null_reply:              return "the server answered with null";
                    case errc::unexpected_type:         return "the reply is of another type";
                    case errc::not_a_number:            return "the reply is not a number";
                    case errc::tls_setup_failed:        return "TLS could not be set up";
                    case errc::ca_file_not_found:       return "SSL_CERT_FILE names a file that does not exist";
                    case errc::ca_dir_not_found:        return "SSL_CERT_DIR names a directory that does not exist";
                    case errc::ca_file_invalid:         return "CA certificate file could not be loaded";
                    case errc::no_ca_certificates:      return "no CA certificates found; set SSL_CERT_FILE or SSL_CERT_DIR";
                    case errc::ca_certificates_invalid: return "the CA certificates in the options could not be loaded";
                    default: std::unreachable();
                }
            }
        };
    }

    const std::error_category& redis_category() noexcept {
        static const Category category;
        return category;
    }
}
