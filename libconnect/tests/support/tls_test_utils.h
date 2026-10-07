#pragma once

// Helpers for tests against local TLS servers: a self-signed certificate for "localhost",
// environment variables, and listening on both loopback addresses.

#include <cstdint>
#include <cstdlib>
#include <functional>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#ifdef _WIN32
#include <process.h>
#else
#include <unistd.h>
#endif

#include <boost/asio/io_context.hpp>
#include <boost/asio/ip/tcp.hpp>
#include <boost/asio/ip/v6_only.hpp>

#include <openssl/bio.h>
#include <openssl/ec_key.h>
#include <openssl/evp.h>
#include <openssl/nid.h>
#include <openssl/pem.h>
#include <openssl/x509.h>

namespace scoof::test {
    inline void set_env(const char* name, const std::string& value) {
#ifdef _WIN32
        ::_putenv_s(name, value.c_str());
#else
        ::setenv(name, value.c_str(), 1);
#endif
    }

    inline void unset_env(const char* name) {
#ifdef _WIN32
        ::_putenv_s(name, ""); // an empty value removes the variable
#else
        ::unsetenv(name);
#endif
    }

    inline int process_id() {
#ifdef _WIN32
        return ::_getpid();
#else
        return ::getpid();
#endif
    }

    struct Certificate final {
        std::string cert_pem;
        std::string key_pem;
    };

    inline void check(const bool ok, const char* what) {
        if (!ok) {
            throw std::runtime_error(what);
        }
    }

    inline std::string to_pem(const std::function<int(BIO*)>& write) {
        const bssl::UniquePtr<BIO> bio(BIO_new(BIO_s_mem()));
        check(bio && write(bio.get()), "PEM_write");
        const std::uint8_t* data = nullptr;
        std::size_t size = 0;
        check(BIO_mem_contents(bio.get(), &data, &size), "BIO_mem_contents");
        return {reinterpret_cast<const char*>(data), size};
    }

    // A self-signed certificate for "localhost", valid for an hour either side of now.
    inline Certificate make_localhost_certificate() {
        const bssl::UniquePtr<EVP_PKEY> key(EVP_PKEY_new());
        bssl::UniquePtr<EC_KEY> ec(EC_KEY_new_by_curve_name(NID_X9_62_prime256v1));
        check(key && ec && EC_KEY_generate_key(ec.get()), "EC_KEY_generate_key");
        check(EVP_PKEY_assign_EC_KEY(key.get(), ec.release()), "EVP_PKEY_assign_EC_KEY");

        const bssl::UniquePtr<X509> cert(X509_new());
        check(cert != nullptr, "X509_new");
        check(X509_set_version(cert.get(), X509_VERSION_3), "X509_set_version");
        check(ASN1_INTEGER_set(X509_get_serialNumber(cert.get()), 1), "ASN1_INTEGER_set");
        check(X509_gmtime_adj(X509_getm_notBefore(cert.get()), -3600), "notBefore");
        check(X509_gmtime_adj(X509_getm_notAfter(cert.get()), 3600), "notAfter");

        X509_NAME* name = X509_get_subject_name(cert.get());
        check(X509_NAME_add_entry_by_txt(name, "CN", MBSTRING_ASC, reinterpret_cast<const std::uint8_t*>("localhost"), -1, -1, 0), "CN");
        check(X509_set_issuer_name(cert.get(), name), "X509_set_issuer_name");
        check(X509_set_pubkey(cert.get(), key.get()), "X509_set_pubkey");

        // Host name verification only looks at the subject alternative names.
        const bssl::UniquePtr<X509_EXTENSION> san(X509V3_EXT_nconf_nid(nullptr, nullptr, NID_subject_alt_name, "DNS:localhost"));
        check(san && X509_add_ext(cert.get(), san.get(), -1), "subjectAltName");
        check(X509_sign(cert.get(), key.get(), EVP_sha256()), "X509_sign");

        return {
            .cert_pem = to_pem([&](BIO* bio) { return PEM_write_bio_X509(bio, cert.get()); }),
            .key_pem = to_pem([&](BIO* bio) { return PEM_write_bio_PrivateKey(bio, key.get(), nullptr, nullptr, 0, nullptr, nullptr); }),
        };
    }

    // Sets an environment variable for its lifetime, then restores the old value.
    class ScopedEnv final {
    public:
        ScopedEnv(const char* name, const std::string& value):
            _name(name) {
            if (const char* old = std::getenv(name)) {
                _old = old;
            }
            set_env(name, value);
        }

        ~ScopedEnv() {
            if (_old) {
                set_env(_name, *_old);
            } else {
                unset_env(_name);
            }
        }

        ScopedEnv(const ScopedEnv&) = delete;
        ScopedEnv& operator=(const ScopedEnv&) = delete;

    private:
        const char* _name;
        std::optional<std::string> _old;
    };

    // Acceptors listening on one port on both 127.0.0.1 and ::1: "localhost" may resolve to
    // either first, and a refused attempt on the other can take seconds (about 2s on Windows).
    struct Loopback final {
        std::vector<boost::asio::ip::tcp::acceptor> acceptors;
        boost::asio::ip::port_type port{};
    };

    inline Loopback listen_on_loopback(boost::asio::io_context& io) {
        namespace asio = boost::asio;
        using tcp = asio::ip::tcp;
        for (int attempt = 0; attempt < 10; ++attempt) {
            Loopback result;
            result.acceptors.emplace_back(io, tcp::endpoint{asio::ip::address_v4::loopback(), 0});
            result.port = result.acceptors.front().local_endpoint().port();

            tcp::acceptor v6(io);
            boost::system::error_code ec;
            v6.open(tcp::v6(), ec);
            if (ec) {
                return result; // no IPv6 here, so "localhost" is IPv4 only
            }
            v6.set_option(asio::ip::v6_only(true), ec);
            v6.bind({asio::ip::address_v6::loopback(), result.port}, ec);
            if (ec == boost::system::errc::address_not_available) {
                return result; // ::1 is not configured
            }
            if (!ec) {
                v6.listen(asio::socket_base::max_listen_connections, ec);
            }
            if (!ec) {
                result.acceptors.push_back(std::move(v6));
                return result;
            }
            // The port is taken on ::1; try another.
        }
        throw std::runtime_error("no port is free on both 127.0.0.1 and ::1");
    }
}
