#include "TlsContext.h"

#include <cstdlib>
#include <filesystem>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

#include <openssl/x509.h>

namespace scoof::ws::detail {
    namespace ssl = boost::asio::ssl;

    namespace {
        // A place CA certificates are looked for.
        struct Location final {
            std::string path;
            const char* env{nullptr}; // the variable that named it, or null for a built-in default
        };

        [[noreturn]]
        void fail(const std::error_code ec, const std::string& what) {
            throw std::system_error(ec, what);
        }

        const char* non_empty_env(const char* name) {
            const char* value = std::getenv(name);
            return value != nullptr && *value != '\0' ? value : nullptr;
        }

        Location ca_file() {
            const char* env = X509_get_default_cert_file_env();
            if (const char* path = non_empty_env(env)) {
                return {path, env};
            }
            return {X509_get_default_cert_file()};
        }

        std::vector<Location> ca_dirs() {
            const char* env = X509_get_default_cert_dir_env();
            const char* paths = non_empty_env(env);
            if (paths == nullptr) {
                return {{X509_get_default_cert_dir()}};
            }

            std::vector<Location> dirs;
            std::string_view rest = paths;
            while (!rest.empty()) {
                const auto separator = rest.find(':');
                if (const auto dir = rest.substr(0, separator); !dir.empty()) {
                    dirs.push_back({std::string(dir), env});
                }
                rest = separator == std::string_view::npos ? std::string_view{} : rest.substr(separator + 1);
            }
            return dirs;
        }

        // Whether `location` exists. A missing built-in default is fine, since distributions
        // keep their CA store in different places, but a location named in the environment
        // must exist.
        bool exists(const Location& location, const bool directory) {
            std::error_code ignored; // an error here only means it cannot be used
            const auto status = std::filesystem::status(location.path, ignored);
            const bool found = directory ? std::filesystem::is_directory(status) : std::filesystem::is_regular_file(status);
            if (!found && location.env != nullptr) {
                fail(std::make_error_code(std::errc::no_such_file_or_directory),
                     std::string(location.env) + " names no " + (directory ? "directory" : "file") + ": " + location.path);
            }
            return found;
        }

        ssl::context new_client_context() {
            try {
                return ssl::context(ssl::context::tls_client);
            } catch (const boost::system::system_error& e) {
                fail(e.code(), "creating the TLS context");
            }
        }
    }

    ssl::context make_tls_context() {
        auto tls = new_client_context();
        boost::system::error_code ec;
        tls.set_verify_mode(ssl::verify_peer, ec);
        if (ec) {
            fail(ec, "setting the TLS verify mode");
        }

        std::string searched;
        bool found = false;
        if (const auto file = ca_file(); exists(file, false)) {
            tls.load_verify_file(file.path, ec);
            if (ec) {
                fail(ec, "loading CA certificates from " + file.path);
            }
            found = true;
        } else {
            searched += file.path;
        }

        // Directories are only indexed here; their certificates are read during verification.
        for (const auto& dir: ca_dirs()) {
            if (!exists(dir, true)) {
                searched += (searched.empty() ? "" : ", ") + dir.path;
                continue;
            }

            tls.add_verify_path(dir.path, ec);
            if (ec) {
                fail(ec, "adding CA directory " + dir.path);
            }
            found = true;
        }

        if (!found) {
            fail(std::make_error_code(std::errc::no_such_file_or_directory),
                 "no CA certificates found in " + searched + "; set SSL_CERT_FILE or SSL_CERT_DIR");
        }
        return tls;
    }
}
