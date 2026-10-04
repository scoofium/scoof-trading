#pragma once

#include <cstdint>
#include <system_error>
#include <utility>

// Why TLS could not be set up. Each client maps TlsSetupFailure to its own error codes, so this
// is not part of either public API.
namespace scoof::tls {
    // Why a TLS context could not be set up.
    enum class TlsSetupFailure: std::uint8_t {
        context_failed,          // the context could not be created or configured
        ca_file_not_found,       // SSL_CERT_FILE names a file that does not exist
        ca_dir_not_found,        // SSL_CERT_DIR names a directory that does not exist
        ca_file_invalid,         // the CA file could not be loaded, e.g. it holds no certificates
        no_ca_certificates,      // no CA file or directory exists, and no CA bundle was built in
        ca_certificates_invalid, // the pinned PEM certificates hold no usable certificate
    };

    struct TlsSetupError final {
        TlsSetupFailure failure;
        std::error_code cause; // the underlying BoringSSL or file system error
    };

    // The client error code `failure` is reported as; each client's errc has these members.
    template<typename Errc>
    [[nodiscard]]
    constexpr Errc to_errc(const TlsSetupFailure failure) noexcept {
        switch (failure) {
            case TlsSetupFailure::context_failed:          return Errc::tls_setup_failed;
            case TlsSetupFailure::ca_file_not_found:       return Errc::ca_file_not_found;
            case TlsSetupFailure::ca_dir_not_found:        return Errc::ca_dir_not_found;
            case TlsSetupFailure::ca_file_invalid:         return Errc::ca_file_invalid;
            case TlsSetupFailure::no_ca_certificates:      return Errc::no_ca_certificates;
            case TlsSetupFailure::ca_certificates_invalid: return Errc::ca_certificates_invalid;
        }
        std::unreachable();
    }
}
