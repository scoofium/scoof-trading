#include "connect/redis/details/RedisTls.h"

#include <string>
#include <utility>

#include <boost/asio/ip/address.hpp>
#include <boost/asio/ssl/host_name_verification.hpp>

#include <openssl/err.h>
#include <openssl/ssl.h>

#include "connect/redis/error/RedisError.h"
#include "connect/tls/TlsContext.h"
#include "connect/tls/TlsSetupFailure.h"

namespace scoof::redis::detail {
    namespace ssl = boost::asio::ssl;

    namespace {
        void free_name(void*, void* name, CRYPTO_EX_DATA*, int, long, void*) {
            delete static_cast<std::string*>(name);
        }

        // Where the context keeps the name to send, owned by it, and freed with it. Asio keeps
        // its verify callback in the context's app data, so that is not free for this.
        int name_index() {
            static const int index = SSL_CTX_get_ex_new_index(0, nullptr, nullptr, nullptr, free_name);
            return index;
        }

        // Called as each handshake starts, before the ClientHello is written, which is the
        // last moment the name can be set on a stream that Boost.Redis made.
        void send_name(const SSL* ssl, const int type, int) {
            if (type != SSL_CB_HANDSHAKE_START) {
                return;
            }
            const auto* name = static_cast<const std::string*>(SSL_CTX_get_ex_data(SSL_get_SSL_CTX(ssl), name_index()));
            if (name == nullptr) {
                return;
            }
            // The callback is given the stream as const, as most of what it is told of is
            // only to look at; setting the name before the handshake has read it is safe.
            // That fails only when out of memory, and the handshake then goes ahead without
            // the name: a server that needs it fails it, and the certificate's name is still
            // checked.
            if (SSL_set_tlsext_host_name(const_cast<SSL*>(ssl), name->c_str()) != 1) {
                ERR_clear_error();
            }
        }

        bool is_address(const std::string& host) {
            boost::system::error_code ec;
            const auto address = boost::asio::ip::make_address(host, ec);
            return !ec && !address.is_unspecified();
        }
    }

    [[nodiscard]]
    std::expected<ssl::context, std::error_code> make_redis_tls(const std::string& host, const RedisOptions& options) {
        if (!options.tls) {
            return ssl::context(ssl::context::tls_client);
        }

        auto tls = tls::make_tls_context(options.ca_certificates);
        if (!tls) {
            return std::unexpected(make_error_code(tls::to_errc<errc>(tls.error().failure)));
        }

        boost::system::error_code ec;
        tls->set_verify_callback(ssl::host_name_verification(host), ec);
        if (ec) {
            return std::unexpected(make_error_code(errc::tls_setup_failed));
        }

        if (!is_address(host)) {
            const int index = name_index();
            if (index < 0) {
                return std::unexpected(make_error_code(errc::tls_setup_failed));
            }
            // The context owns it from here, and frees it through free_name().
            auto* name = new std::string(host);
            if (SSL_CTX_set_ex_data(tls->native_handle(), index, name) != 1) {
                delete name;
                return std::unexpected(make_error_code(errc::tls_setup_failed));
            }
            SSL_CTX_set_info_callback(tls->native_handle(), send_name);
        }
        return std::move(*tls);
    }
}
