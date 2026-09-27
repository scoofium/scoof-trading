// Tests for WSClient's idle timeout against a local TLS WebSocket server, so they need no
// internet access. The server's certificate is made at startup and trusted through
// SSL_CERT_FILE, which the client honours.

#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <optional>
#include <stdexcept>
#include <string>
#include <thread>

#include <unistd.h>

#include <gtest/gtest.h>

#include <boost/asio/ip/tcp.hpp>
#include <boost/asio/ssl.hpp>
#include <boost/beast/core.hpp>
#include <boost/beast/ssl.hpp>
#include <boost/beast/websocket.hpp>

#include <openssl/bio.h>
#include <openssl/ec_key.h>
#include <openssl/evp.h>
#include <openssl/nid.h>
#include <openssl/pem.h>
#include <openssl/x509.h>

#include "ws/WSClient.h"
#include "ws_test_utils.h"

namespace {
    namespace asio = boost::asio;
    namespace beast = boost::beast;
    namespace websocket = beast::websocket;
    namespace ssl = asio::ssl;
    using tcp = asio::ip::tcp;
    using boost::system::error_code;

    using scoof::ws::Endpoint;
    using scoof::ws::Options;
    using scoof::ws::WSClient;
    using scoof::ws::test::Recorder;
    using scoof::ws::test::run_with_deadline;
    using namespace std::chrono_literals;

    constexpr auto IDLE_TIMEOUT = 500ms;

    struct Certificate final {
        std::string cert_pem;
        std::string key_pem;
    };

    void check(const bool ok, const char* what) {
        if (!ok) {
            throw std::runtime_error(what);
        }
    }

    std::string to_pem(const std::function<int(BIO*)>& write) {
        const bssl::UniquePtr<BIO> bio(BIO_new(BIO_s_mem()));
        check(bio && write(bio.get()), "PEM_write");
        const std::uint8_t* data = nullptr;
        std::size_t size = 0;
        check(BIO_mem_contents(bio.get(), &data, &size), "BIO_mem_contents");
        return {reinterpret_cast<const char*>(data), size};
    }

    // A self-signed certificate for "localhost", valid for an hour either side of now.
    Certificate make_localhost_certificate() {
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

    // A TLS WebSocket server on 127.0.0.1 that accepts one client, on its own thread.
    class LocalServer final {
    public:
        enum class Mode {
            answer_pings, // keeps reading, so Beast answers pings with pongs; sends nothing
            silent,       // stops reading after the handshake, as a hung peer would
        };

        LocalServer(const Certificate& certificate, const Mode mode):
            _mode(mode),
            _tls(ssl::context::tls_server),
            _acceptor(_io, {asio::ip::make_address("127.0.0.1"), 0}) {
            _tls.use_certificate_chain(asio::buffer(certificate.cert_pem));
            _tls.use_private_key(asio::buffer(certificate.key_pem), ssl::context::pem);
            _acceptor.async_accept([this](const error_code ec, tcp::socket socket) {
                if (!ec) {
                    on_accept(std::move(socket));
                }
            });
            _thread = std::jthread([this] { _io.run(); });
        }

        ~LocalServer() {
            _io.stop();
        }

        [[nodiscard]]
        Endpoint endpoint() const {
            return {.host = "localhost", .port = std::to_string(_acceptor.local_endpoint().port())};
        }

    private:
        void on_accept(tcp::socket socket) {
            _ws.emplace(std::move(socket), _tls);
            _ws->next_layer().async_handshake(ssl::stream_base::server, [this](const error_code ec) {
                if (ec) {
                    return;
                }

                _ws->async_accept([this](const error_code accept_ec) {
                    if (!accept_ec && _mode == Mode::answer_pings) {
                        read();
                    }
                });
            });
        }

        void read() {
            _ws->async_read(_buffer, [this](const error_code ec, std::size_t) {
                if (!ec) {
                    _buffer.clear();
                    read();
                }
            });
        }

        Mode _mode;
        asio::io_context _io;
        ssl::context _tls;
        tcp::acceptor _acceptor;
        std::optional<websocket::stream<beast::ssl_stream<beast::tcp_stream>>> _ws;
        beast::flat_buffer _buffer;
        std::jthread _thread; // last, so it is joined before the rest is destroyed
    };

    class WSKeepAliveTest : public testing::Test {
    protected:
        static void SetUpTestSuite() {
            certificate = make_localhost_certificate();
            ca_file = std::filesystem::temp_directory_path() / ("ws_keepalive_test_" + std::to_string(::getpid()) + ".pem");
            std::ofstream(ca_file) << certificate.cert_pem;
            ::setenv("SSL_CERT_FILE", ca_file.c_str(), 1);
        }

        static void TearDownTestSuite() {
            ::unsetenv("SSL_CERT_FILE");
            std::error_code ignored;
            std::filesystem::remove(ca_file, ignored);
        }

        static inline Certificate certificate;
        static inline std::filesystem::path ca_file;
    };
}

TEST_F(WSKeepAliveTest, QuietConnectionStaysOpenWhileServerAnswersPings) {
    const LocalServer server(certificate, LocalServer::Mode::answer_pings);
    const WSClient client;
    Recorder rec;
    client.connect(server.endpoint(), rec.callbacks(), {.idle_timeout = IDLE_TIMEOUT});

    // Several idle timeouts with no messages either way; only pings and pongs flow.
    constexpr auto quiet_for = 4 * IDLE_TIMEOUT;
    const auto start = std::chrono::steady_clock::now();
    std::jthread closer([&client, quiet_for] {
        std::this_thread::sleep_for(quiet_for);
        client.close();
    });
    run_with_deadline(client, 10s);

    ASSERT_EQ(rec.closes, 1) << "timed out";
    EXPECT_EQ(rec.opens, 1);
    EXPECT_FALSE(rec.close_error) << rec.close_error.message();
    EXPECT_GE(std::chrono::steady_clock::now() - start, quiet_for);
}

TEST_F(WSKeepAliveTest, UnresponsiveServerTimesOut) {
    const LocalServer server(certificate, LocalServer::Mode::silent);
    const WSClient client;
    Recorder rec;
    std::optional<std::chrono::steady_clock::time_point> opened;
    auto callbacks = rec.callbacks();
    callbacks.on_open = [&] {
        ++rec.opens;
        opened = std::chrono::steady_clock::now();
    };
    client.connect(server.endpoint(), std::move(callbacks), {.idle_timeout = IDLE_TIMEOUT});

    run_with_deadline(client, 10s);

    ASSERT_EQ(rec.closes, 1) << "the dead connection was not detected";
    ASSERT_EQ(rec.opens, 1);
    EXPECT_EQ(rec.close_error, std::error_code(error_code(beast::error::timeout))) << rec.close_error.message();
    const auto detected_after = std::chrono::steady_clock::now() - *opened;
    EXPECT_GE(detected_after, IDLE_TIMEOUT);
    EXPECT_LT(detected_after, 3 * IDLE_TIMEOUT);
}
