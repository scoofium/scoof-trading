#include "connect/tls/TlsContext.h"

#include <cstdlib>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

#include <boost/asio/ssl/host_name_verification.hpp>

#include <openssl/err.h>
#include <openssl/ssl.h>
#include <openssl/x509.h>

#include "connect/tls/CaBundle.h"

namespace scoof::tls {
    namespace ssl = boost::asio::ssl;

    namespace {
        // A place CA certificates are looked for.
        struct Location final {
            std::string path;
            bool from_env{false}; // named in the environment rather than a built-in default
        };

        std::unexpected<TlsSetupError> fail(const TlsSetupFailure failure, const std::error_code cause) {
            return std::unexpected(TlsSetupError{.failure = failure, .cause = cause});
        }

        std::error_code last_ssl_error() {
            return boost::system::error_code(static_cast<int>(ERR_get_error()), boost::asio::error::get_ssl_category());
        }

        const char* non_empty_env(const char* name) {
            const char* value = std::getenv(name);
            return value != nullptr && *value != '\0' ? value : nullptr;
        }

        Location ca_file() {
            if (const char* path = non_empty_env(X509_get_default_cert_file_env())) {
                return {path, true};
            }
            return {X509_get_default_cert_file()};
        }

        std::vector<Location> ca_dirs() {
            const char* paths = non_empty_env(X509_get_default_cert_dir_env());
            if (paths == nullptr) {
                return {{X509_get_default_cert_dir()}};
            }

            std::vector<Location> dirs;
            std::string_view rest = paths;
            while (!rest.empty()) {
                const auto separator = rest.find(':');
                if (const auto dir = rest.substr(0, separator); !dir.empty()) {
                    dirs.push_back({std::string(dir), true});
                }
                rest = separator == std::string_view::npos ? std::string_view{} : rest.substr(separator + 1);
            }
            return dirs;
        }

        bool exists(const Location& location, const bool directory) {
            std::error_code ignored; // an error here only means it cannot be used
            const auto status = std::filesystem::status(location.path, ignored);
            return directory ? std::filesystem::is_directory(status) : std::filesystem::is_regular_file(status);
        }
    }

    [[nodiscard]]
    std::expected<ssl::context, TlsSetupError> make_tls_context(const std::string_view ca_certificates) {
        // Built by hand, since ssl::context's own constructor throws when this fails.
        ERR_clear_error();
        SSL_CTX* native = SSL_CTX_new(TLS_client_method());
        if (native == nullptr) {
            return fail(TlsSetupFailure::context_failed, last_ssl_error());
        }
        ssl::context tls(native); // takes ownership; throws only for a null handle

        boost::system::error_code ec;
        tls.set_verify_mode(ssl::verify_peer, ec);
        if (ec) {
            return fail(TlsSetupFailure::context_failed, ec);
        }

        if (!ca_certificates.empty()) {
            tls.add_certificate_authority(boost::asio::buffer(ca_certificates), ec);
            if (ec) {
                return fail(TlsSetupFailure::ca_certificates_invalid, ec);
            }
            return tls;
        }

        // A missing built-in default is fine, since distributions keep their CA store in
        // different places, but a location named in the environment must exist.
        const auto not_found = std::make_error_code(std::errc::no_such_file_or_directory);
        bool found = false;
        if (const auto file = ca_file(); exists(file, false)) {
            tls.load_verify_file(file.path, ec);
            if (ec) {
                return fail(TlsSetupFailure::ca_file_invalid, ec);
            }
            found = true;
        } else if (file.from_env) {
            return fail(TlsSetupFailure::ca_file_not_found, not_found);
        }

        // Directories are only indexed here; their certificates are read during verification.
        for (const auto& dir: ca_dirs()) {
            if (!exists(dir, true)) {
                if (dir.from_env) {
                    return fail(TlsSetupFailure::ca_dir_not_found, not_found);
                }
                continue;
            }

            tls.add_verify_path(dir.path, ec);
            if (ec) {
                return fail(TlsSetupFailure::context_failed, ec);
            }
            found = true;
        }

        if (!found) {
            const auto bundle = ca_bundle();
            if (bundle.empty()) {
                return fail(TlsSetupFailure::no_ca_certificates, not_found);
            }
            tls.add_certificate_authority(boost::asio::buffer(bundle), ec);
            if (ec) {
                return fail(TlsSetupFailure::context_failed, ec);
            }
        }
        return tls;
    }

    boost::system::error_code prepare_client_stream(boost::beast::ssl_stream<boost::beast::tcp_stream>& stream, const std::string& host) {
        if (!SSL_set_tlsext_host_name(stream.native_handle(), host.c_str())) {
            return {static_cast<int>(ERR_get_error()), boost::asio::error::get_ssl_category()};
        }
        stream.set_verify_callback(ssl::host_name_verification(host));

        // Only a latency optimisation, so a failure to set it is no reason to fail the connection.
        boost::system::error_code ignored;
        boost::beast::get_lowest_layer(stream).socket().set_option(boost::asio::ip::tcp::no_delay(true), ignored);
        return {};
    }
}
