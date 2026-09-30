// Tests for WSClient against a local TLS WebSocket server, so they need no internet
// access: the idle timeout, and what on_close reports for each way a connection can end.
// The server's certificate is made at startup and trusted through SSL_CERT_FILE, which
// the client honours.

#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <expected>
#include <filesystem>
#include <fstream>
#include <functional>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <thread>
#include <variant>
#include <vector>

#ifdef _WIN32
#include <process.h>
#else
#include <unistd.h>
#endif

#include <gtest/gtest.h>

#include <boost/asio/ip/tcp.hpp>
#include <boost/asio/ip/v6_only.hpp>
#include <boost/asio/ssl.hpp>
#include <boost/asio/write.hpp>
#include <boost/beast/core.hpp>
#include <boost/beast/http.hpp>
#include <boost/beast/ssl.hpp>
#include <boost/beast/websocket.hpp>

#include <openssl/bio.h>
#include <openssl/ec_key.h>
#include <openssl/evp.h>
#include <openssl/nid.h>
#include <openssl/pem.h>
#include <openssl/x509.h>

#include "ws/WSClient.h"
#include "ws/detail/CaBundle.h"
#include "ws_test_utils.h"

namespace {
    namespace asio = boost::asio;
    namespace beast = boost::beast;
    namespace http = beast::http;
    namespace websocket = beast::websocket;
    namespace ssl = asio::ssl;
    using tcp = asio::ip::tcp;
    using boost::system::error_code;

    using scoof::ws::WSCloseInfo;
    using scoof::ws::WSEndpoint;
    using scoof::ws::WSOptions;
    using scoof::ws::WSStage;
    using scoof::ws::errc;
    using scoof::ws::WSClient;
    using scoof::ws::test::Recorder;
    using scoof::ws::test::connect_or_throw;
    using scoof::ws::test::run_with_deadline;
    using namespace std::chrono_literals;

    void set_env(const char* name, const std::string& value) {
#ifdef _WIN32
        ::_putenv_s(name, value.c_str());
#else
        ::setenv(name, value.c_str(), 1);
#endif
    }

    void unset_env(const char* name) {
#ifdef _WIN32
        ::_putenv_s(name, ""); // an empty value removes the variable
#else
        ::unsetenv(name);
#endif
    }

    int process_id() {
#ifdef _WIN32
        return ::_getpid();
#else
        return ::getpid();
#endif
    }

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

    // A TLS WebSocket server on the loopback addresses that accepts one client, on its own
    // thread, and treats it according to a script.
    class LocalServer final {
    public:
        // Keeps reading, so Beast answers pings with pongs; sends nothing.
        struct AnswerPings final {};
        // Stops reading after the handshake, as a hung peer would.
        struct Silent final {};
        // Sends a close frame right after the handshake.
        struct Close final {
            websocket::close_code code;
            std::string reason;
        };
        // Sends a close frame and closes TCP without waiting for the reply, as Binance does.
        struct CloseAndDrop final {
            std::uint16_t code;
            std::string reason;
        };
        // Closes TCP right after the handshake, without a close frame.
        struct Drop final {};
        // Answers the upgrade request with an HTTP error instead of accepting it.
        struct Decline final {
            http::status status;
            std::string body;
        };
        using Script = std::variant<AnswerPings, Silent, Close, CloseAndDrop, Drop, Decline>;

        LocalServer(const Certificate& certificate, Script script):
            _script(std::move(script)),
            _tls(ssl::context::tls_server) {
            _tls.use_certificate_chain(asio::buffer(certificate.cert_pem));
            _tls.use_private_key(asio::buffer(certificate.key_pem), ssl::context::pem);
            listen_on_loopback();
            for (auto& acceptor : _acceptors) {
                acceptor.async_accept([this](const error_code ec, tcp::socket socket) {
                    if (!ec && !_ws) {
                        on_accept(std::move(socket));
                    }
                });
            }
            _thread = std::jthread([this] { _io.run(); });
        }

        ~LocalServer() {
            _io.stop();
        }

        LocalServer(const LocalServer&) = delete;
        LocalServer& operator=(const LocalServer&) = delete;

        [[nodiscard]]
        std::string port() const {
            return std::to_string(_port);
        }

        [[nodiscard]]
        WSEndpoint endpoint() const {
            return {.host = "localhost", .port = port()};
        }

    private:
        // Listens on one port on both 127.0.0.1 and ::1: "localhost" may resolve to either
        // first, and a refused attempt on the other can take seconds (about 2s on Windows).
        void listen_on_loopback() {
            for (int attempt = 0; attempt < 10; ++attempt) {
                _acceptors.clear();
                _acceptors.emplace_back(_io, tcp::endpoint{asio::ip::address_v4::loopback(), 0});
                _port = _acceptors.front().local_endpoint().port();

                tcp::acceptor v6(_io);
                error_code ec;
                v6.open(tcp::v6(), ec);
                if (ec) {
                    return; // no IPv6 here, so "localhost" is IPv4 only
                }
                v6.set_option(asio::ip::v6_only(true), ec);
                v6.bind({asio::ip::address_v6::loopback(), _port}, ec);
                if (ec == boost::system::errc::address_not_available) {
                    return; // ::1 is not configured
                }
                if (!ec) {
                    v6.listen(asio::socket_base::max_listen_connections, ec);
                }
                if (!ec) {
                    _acceptors.push_back(std::move(v6));
                    return;
                }
                // The port is taken on ::1; try another.
            }
            throw std::runtime_error("no port is free on both 127.0.0.1 and ::1");
        }

        void on_accept(tcp::socket socket) {
            _ws.emplace(std::move(socket), _tls);
            _ws->next_layer().async_handshake(ssl::stream_base::server, [this](const error_code ec) {
                if (ec) {
                    return;
                }

                if (const auto* decline = std::get_if<Decline>(&_script)) {
                    return this->decline(*decline);
                }

                _ws->async_accept([this](const error_code accept_ec) {
                    if (!accept_ec) {
                        on_open();
                    }
                });
            });
        }

        void on_open() {
            if (std::holds_alternative<AnswerPings>(_script)) {
                read();
            } else if (const auto* close = std::get_if<Close>(&_script)) {
                _ws->async_close(websocket::close_reason(close->code, close->reason), [](error_code) {});
            } else if (const auto* close_and_drop = std::get_if<CloseAndDrop>(&_script)) {
                // Written by hand, since async_close would wait for the client's reply.
                _raw_frame = {'\x88', static_cast<char>(2 + close_and_drop->reason.size())}; // FIN + close, unmasked
                _raw_frame += static_cast<char>(close_and_drop->code >> 8);
                _raw_frame += static_cast<char>(close_and_drop->code & 0xff);
                _raw_frame += close_and_drop->reason;
                asio::async_write(_ws->next_layer(), asio::buffer(_raw_frame), [this](error_code, std::size_t) {
                    drop();
                });
            } else if (std::holds_alternative<Drop>(_script)) {
                drop();
            }
        }

        void drop() {
            error_code ignored;
            beast::get_lowest_layer(*_ws).socket().close(ignored);
        }

        void read() {
            _ws->async_read(_buffer, [this](const error_code ec, std::size_t) {
                if (!ec) {
                    _buffer.clear();
                    read();
                }
            });
        }

        void decline(const Decline& decline) {
            http::async_read(_ws->next_layer(), _buffer, _request, [this, decline](const error_code ec, std::size_t) {
                if (ec) {
                    return;
                }

                _response = {decline.status, _request.version()};
                _response.body() = decline.body;
                _response.prepare_payload();
                http::async_write(_ws->next_layer(), _response, [](error_code, std::size_t) {});
            });
        }

        Script _script;
        asio::io_context _io;
        ssl::context _tls;
        std::vector<tcp::acceptor> _acceptors;
        asio::ip::port_type _port{};
        std::optional<websocket::stream<beast::ssl_stream<beast::tcp_stream>>> _ws;
        beast::flat_buffer _buffer;
        http::request<http::string_body> _request;
        http::response<http::string_body> _response;
        std::string _raw_frame;
        std::jthread _thread; // last, so it is joined before the rest is destroyed
    };

    // Trusts the local server's certificate for the whole suite.
    class LocalServerTest: public testing::Test {
    protected:
        static void SetUpTestSuite() {
            certificate = make_localhost_certificate();
            ca_file = std::filesystem::temp_directory_path() / ("ws_local_test_" + std::to_string(process_id()) + ".pem");
            std::ofstream(ca_file) << certificate.cert_pem;
            set_env("SSL_CERT_FILE", ca_file.string());
        }

        static void TearDownTestSuite() {
            unset_env("SSL_CERT_FILE");
            std::error_code ignored;
            std::filesystem::remove(ca_file, ignored);
        }

        // Connects to `endpoint` and runs until the connection ends, or for at most 10s.
        // Every script here ends the connection at once, so run() must return promptly once
        // on_close has been called.
        static Recorder connect_and_run(WSEndpoint endpoint) {
            Recorder rec;
            std::optional<std::chrono::steady_clock::time_point> closed;
            auto callbacks = rec.callbacks();
            callbacks.on_close = [&closed, on_close = std::move(callbacks.on_close)](const WSCloseInfo& info) {
                closed = std::chrono::steady_clock::now();
                on_close(info);
            };
            const WSClient client = connect_or_throw(WSClient::connect(std::move(endpoint), std::move(callbacks)));
            run_with_deadline(client, 10s);
            if (closed) {
                EXPECT_LT(std::chrono::steady_clock::now() - *closed, 2s) << "run() kept going after the connection ended";
            }
            return rec;
        }

        static inline Certificate certificate;
        static inline std::filesystem::path ca_file;
    };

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

    // Connects with the current CA settings and `options` to a server that answers pings, and
    // closes as soon as the connection is open, so a clean close means TLS was set up.
    std::expected<Recorder, std::error_code> try_connect_with_current_ca_settings(const Certificate& certificate, WSOptions options = {}) {
        const LocalServer server(certificate, LocalServer::AnswerPings{});
        Recorder rec;
        const WSClient* client = nullptr;
        auto callbacks = rec.callbacks();
        callbacks.on_open = [&] {
            ++rec.opens;
            client->close();
        };
        auto connected = WSClient::connect(server.endpoint(), std::move(callbacks), std::move(options));
        if (!connected) {
            return std::unexpected(connected.error());
        }

        client = &*connected;
        run_with_deadline(*connected, 10s);
        return rec;
    }

    Recorder connect_with_current_ca_settings(const Certificate& certificate, WSOptions options = {}) {
        auto result = try_connect_with_current_ca_settings(certificate, std::move(options));
        if (!result) {
            throw std::system_error(result.error());
        }
        return std::move(*result);
    }

    void expect_setup_failure(const std::expected<Recorder, std::error_code>& rec, const errc expected) {
        ASSERT_FALSE(rec);
        EXPECT_EQ(rec.error(), expected) << rec.error().message();
    }

    class WSKeepAliveTest: public LocalServerTest {};

    class WSTlsSetupTest: public LocalServerTest {};

    class WSCloseInfoTest: public LocalServerTest {};
}

TEST_F(WSKeepAliveTest, QuietConnectionStaysOpenWhileServerAnswersPings) {
    const LocalServer server(certificate, LocalServer::AnswerPings{});
    Recorder rec;
    const WSClient client = connect_or_throw(WSClient::connect(server.endpoint(), rec.callbacks(), {.idle_timeout = IDLE_TIMEOUT}));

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
    EXPECT_EQ(rec.close_info.stage, WSStage::closing);
    EXPECT_GE(std::chrono::steady_clock::now() - start, quiet_for);
}

TEST_F(WSKeepAliveTest, UnresponsiveServerTimesOut) {
    const LocalServer server(certificate, LocalServer::Silent{});
    Recorder rec;
    std::optional<std::chrono::steady_clock::time_point> opened;
    auto callbacks = rec.callbacks();
    callbacks.on_open = [&] {
        ++rec.opens;
        opened = std::chrono::steady_clock::now();
    };
    const WSClient client = connect_or_throw(WSClient::connect(server.endpoint(), std::move(callbacks), {.idle_timeout = IDLE_TIMEOUT}));

    run_with_deadline(client, 10s);

    ASSERT_EQ(rec.closes, 1) << "the dead connection was not detected";
    ASSERT_EQ(rec.opens, 1);
    EXPECT_EQ(rec.close_error, errc::timeout) << rec.close_error.message();
    EXPECT_EQ(rec.close_info.stage, WSStage::open);
    const auto detected_after = std::chrono::steady_clock::now() - *opened;
    EXPECT_GE(detected_after, IDLE_TIMEOUT);
    EXPECT_LT(detected_after, 3 * IDLE_TIMEOUT);
}

TEST_F(WSCloseInfoTest, ServerCloseWithNormalCodeIsClean) {
    const LocalServer server(certificate, LocalServer::Close{websocket::close_code::normal, "done"});
    const auto rec = connect_and_run(server.endpoint());

    ASSERT_EQ(rec.closes, 1) << "timed out";
    EXPECT_EQ(rec.opens, 1);
    EXPECT_FALSE(rec.close_error) << rec.close_error.message();
    EXPECT_EQ(rec.close_info.stage, WSStage::open);
    EXPECT_EQ(rec.close_info.close_code, 1000);
    EXPECT_EQ(rec.close_info.close_reason, "done");
}

TEST_F(WSCloseInfoTest, ServerCloseWithErrorCodeIsReported) {
    const LocalServer server(certificate, LocalServer::Close{websocket::close_code::policy_error, "too many subscriptions"});
    const auto rec = connect_and_run(server.endpoint());

    ASSERT_EQ(rec.closes, 1) << "timed out";
    EXPECT_EQ(rec.opens, 1);
    EXPECT_EQ(rec.close_error, errc::closed_by_server) << rec.close_error.message();
    EXPECT_EQ(rec.close_info.stage, WSStage::open);
    EXPECT_EQ(rec.close_info.close_code, 1008);
    EXPECT_EQ(rec.close_info.close_reason, "too many subscriptions");
}

TEST_F(WSCloseInfoTest, ServerCloseFollowedByDropIsStillAServerClose) {
    const LocalServer server(certificate, LocalServer::CloseAndDrop{1008, "Invalid request"});
    const auto rec = connect_and_run(server.endpoint());

    ASSERT_EQ(rec.closes, 1) << "timed out";
    EXPECT_EQ(rec.opens, 1);
    EXPECT_EQ(rec.close_error, errc::closed_by_server) << rec.close_error.message();
    EXPECT_EQ(rec.close_info.close_code, 1008);
    EXPECT_EQ(rec.close_info.close_reason, "Invalid request");
}

TEST_F(WSCloseInfoTest, NormalServerCloseFollowedByDropIsClean) {
    const LocalServer server(certificate, LocalServer::CloseAndDrop{1000, ""});
    const auto rec = connect_and_run(server.endpoint());

    ASSERT_EQ(rec.closes, 1) << "timed out";
    EXPECT_FALSE(rec.close_error) << rec.close_error.message();
    EXPECT_EQ(rec.close_info.close_code, 1000);
}

TEST_F(WSCloseInfoTest, DroppedConnectionIsLost) {
    const LocalServer server(certificate, LocalServer::Drop{});
    const auto rec = connect_and_run(server.endpoint());

    ASSERT_EQ(rec.closes, 1) << "timed out";
    EXPECT_EQ(rec.opens, 1);
    EXPECT_EQ(rec.close_error, errc::connection_lost) << rec.close_error.message();
    EXPECT_EQ(rec.close_info.stage, WSStage::open);
    EXPECT_TRUE(rec.close_info.cause);
    EXPECT_EQ(rec.close_info.close_code, 0);
}

TEST_F(WSCloseInfoTest, DeclinedUpgradeReportsHttpResponse) {
    const LocalServer server(certificate, LocalServer::Decline{http::status::too_many_requests, "slow down"});
    const auto rec = connect_and_run(server.endpoint());

    ASSERT_EQ(rec.closes, 1) << "timed out";
    EXPECT_EQ(rec.opens, 0);
    EXPECT_EQ(rec.close_error, errc::upgrade_declined) << rec.close_error.message();
    EXPECT_EQ(rec.close_info.stage, WSStage::ws_handshake);
    EXPECT_EQ(rec.close_info.http_status, 429);
    EXPECT_EQ(rec.close_info.http_body, "slow down");
}

TEST_F(WSCloseInfoTest, UntrustedCertificateFailsTls) {
    // The certificate names only "localhost", so it does not match the address.
    const LocalServer server(certificate, LocalServer::AnswerPings{});
    const auto rec = connect_and_run({.host = "127.0.0.1", .port = server.port()});

    ASSERT_EQ(rec.closes, 1) << "timed out";
    EXPECT_EQ(rec.opens, 0);
    EXPECT_EQ(rec.close_error, errc::tls_failed) << rec.close_error.message();
    EXPECT_EQ(rec.close_info.stage, WSStage::tls_handshake);
    EXPECT_TRUE(rec.close_info.cause);
}

TEST_F(WSCloseInfoTest, RefusedConnectionFailsConnect) {
    std::string port;
    {
        // A port that was free a moment ago, so nothing listens on it.
        asio::io_context io;
        const tcp::acceptor acceptor(io, {asio::ip::make_address("127.0.0.1"), 0});
        port = std::to_string(acceptor.local_endpoint().port());
    }
    const auto rec = connect_and_run({.host = "localhost", .port = port});

    ASSERT_EQ(rec.closes, 1) << "timed out";
    EXPECT_EQ(rec.opens, 0);
    EXPECT_EQ(rec.close_error, errc::connect_failed) << rec.close_error.message();
    EXPECT_EQ(rec.close_info.stage, WSStage::connect);
}

TEST_F(WSTlsSetupTest, TrustedCertificateFileIsAccepted) {
    // The suite points SSL_CERT_FILE at the local server's certificate.
    const auto rec = connect_with_current_ca_settings(certificate);

    ASSERT_EQ(rec.closes, 1) << "timed out";
    EXPECT_EQ(rec.opens, 1);
    EXPECT_FALSE(rec.close_error) << rec.close_error.message();
}

TEST_F(WSTlsSetupTest, MissingCertificateFileIsReported) {
    const ScopedEnv env("SSL_CERT_FILE", (std::filesystem::temp_directory_path() / "ws_local_test_missing.pem").string());
    const auto rec = try_connect_with_current_ca_settings(certificate);

    expect_setup_failure(rec, errc::ca_file_not_found);
}

TEST_F(WSTlsSetupTest, UnreadableCertificateFileIsReported) {
    const auto path = std::filesystem::temp_directory_path() / ("ws_local_test_garbage_" + std::to_string(process_id()) + ".pem");
    std::ofstream(path) << "not a certificate\n";
    const ScopedEnv env("SSL_CERT_FILE", path.string());
    const auto rec = try_connect_with_current_ca_settings(certificate);
    std::filesystem::remove(path);

    expect_setup_failure(rec, errc::ca_file_invalid);
}

TEST_F(WSTlsSetupTest, MissingCertificateDirectoryIsReported) {
    const ScopedEnv env("SSL_CERT_DIR", (std::filesystem::temp_directory_path() / "ws_local_test_missing_dir").string());
    const auto rec = try_connect_with_current_ca_settings(certificate);

    expect_setup_failure(rec, errc::ca_dir_not_found);
}

TEST_F(WSTlsSetupTest, FailedSetupReturnsError) {
    const ScopedEnv env("SSL_CERT_FILE", (std::filesystem::temp_directory_path() / "ws_local_test_missing.pem").string());
    Recorder rec;
    const auto client = WSClient::connect({.host = "localhost"}, rec.callbacks());

    ASSERT_FALSE(client);
    EXPECT_EQ(client.error(), errc::ca_file_not_found) << client.error().message();
    EXPECT_EQ(rec.closes, 0);
}

TEST_F(WSTlsSetupTest, PinnedCertificateIsTrustedInsteadOfCaStore) {
    // SSL_CERT_FILE would fail the setup, so connecting shows it was ignored.
    const ScopedEnv env("SSL_CERT_FILE", (std::filesystem::temp_directory_path() / "ws_local_test_missing.pem").string());
    const auto rec = connect_with_current_ca_settings(certificate, {.ca_certificates = certificate.cert_pem});

    ASSERT_EQ(rec.closes, 1) << "timed out";
    EXPECT_EQ(rec.opens, 1);
    EXPECT_FALSE(rec.close_error) << rec.close_error.message();
}

TEST_F(WSTlsSetupTest, CertificateOtherThanPinnedIsRejected) {
    // The suite trusts the server's certificate through SSL_CERT_FILE; pinning replaces that.
    const auto other = make_localhost_certificate();
    const auto rec = connect_with_current_ca_settings(certificate, {.ca_certificates = other.cert_pem});

    ASSERT_EQ(rec.closes, 1) << "timed out";
    EXPECT_EQ(rec.opens, 0);
    EXPECT_EQ(rec.close_error, errc::tls_failed) << rec.close_error.message();
    EXPECT_EQ(rec.close_info.stage, WSStage::tls_handshake);
}

TEST_F(WSTlsSetupTest, InvalidPinnedCertificatesAreReported) {
    const auto rec = try_connect_with_current_ca_settings(certificate, {.ca_certificates = "not a certificate"});

    expect_setup_failure(rec, errc::ca_certificates_invalid);
}

TEST_F(WSTlsSetupTest, BuiltInCaBundleHoldsCertificates) {
    const auto bundle = scoof::ws::detail::ca_bundle();
    if (bundle.empty()) {
        GTEST_SKIP() << "built with SCOOF_EMBED_CA_BUNDLE off";
    }

    const bssl::UniquePtr<BIO> bio(BIO_new_mem_buf(bundle.data(), bundle.size()));
    int count = 0;
    while (const bssl::UniquePtr<X509> cert{PEM_read_bio_X509(bio.get(), nullptr, nullptr, nullptr)}) {
        ++count;
    }
    EXPECT_GT(count, 100);
}

TEST_F(WSTlsSetupTest, WithoutCaSettingsTheLocalCertificateIsUntrusted) {
    if (scoof::ws::detail::ca_bundle().empty()) {
        GTEST_SKIP() << "built with SCOOF_EMBED_CA_BUNDLE off";
    }

    // The system CA store, or where there is none (as on Windows) the built-in bundle, is
    // used: TLS is set up, but neither trusts the local server's self-signed certificate.
    const ScopedEnv env("SSL_CERT_FILE", "");
    const auto rec = connect_with_current_ca_settings(certificate);

    ASSERT_EQ(rec.closes, 1) << "timed out";
    EXPECT_EQ(rec.opens, 0);
    EXPECT_EQ(rec.close_error, errc::tls_failed) << rec.close_error.message();
    EXPECT_EQ(rec.close_info.stage, WSStage::tls_handshake);
}
