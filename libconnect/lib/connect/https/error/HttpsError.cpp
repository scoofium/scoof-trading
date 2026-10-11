#include "connect/https/error/HttpsError.h"

#include <string>
#include <utility>

namespace scoof::https {
    namespace {
        class Category final: public std::error_category {
        public:
            [[nodiscard]]
            const char* name() const noexcept override {
                return "scoof.https";
            }

            [[nodiscard]]
            std::string message(const int value) const override {
                switch (static_cast<errc>(value)) {
                    case errc::resolve_failed:          return "host name could not be resolved";
                    case errc::connect_failed:          return "TCP connection failed";
                    case errc::tls_failed:              return "TLS handshake failed";
                    case errc::timeout:                 return "timed out";
                    case errc::connection_lost:         return "connection lost";
                    case errc::protocol_error:          return "invalid HTTP response";
                    case errc::response_too_large:      return "response body too large";
                    case errc::aborted:                 return "aborted before the response arrived";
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

    const std::error_category& https_category() noexcept {
        static const Category category;
        return category;
    }
}
