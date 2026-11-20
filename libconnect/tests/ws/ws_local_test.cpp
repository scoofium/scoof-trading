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

#include <gtest/gtest.h>

#include <boost/asio/ip/tcp.hpp>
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

#include "connect/https/HttpsClient.h"
#include "connect/io/IOContext.h"
#include "connect/tls/CaBundle.h"
#include "connect/tls/TlsCache.h"
#include "connect/ws/WSClient.h"
#include "connect/ws/error/WSStage.h"
#include "tls_test_utils.h"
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
    using scoof::io::IOContext;
    using scoof::ws::WSClient;
    using scoof::ws::WSConnection;
    using scoof::ws::test::Recorder;
    using scoof::ws::test::connect_or_throw;
    using scoof::ws::test::run_with_deadline;
    using scoof::test::Certificate;
    using scoof::test::ScopedEnv;
    using scoof::test::listen_on_loopback;
    using scoof::test::make_localhost_certificate;
    using scoof::test::process_id;
    using scoof::test::set_env;
    using scoof::test::unset_env;
    using namespace std::chrono_literals;

    constexpr auto IDLE_TIMEOUT = 500ms;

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
            auto loopback = listen_on_loopback(_io);
            _acceptors = std::move(loopback.acceptors);
            _port = loopback.port;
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
            const IOContext context;
            Recorder rec(context);
            std::optional<std::chrono::steady_clock::time_point> closed;
            auto callbacks = rec.callbacks();
            callbacks.on_close = [&closed, on_close = std::move(callbacks.on_close)](const WSCloseInfo& info) {
                closed = std::chrono::steady_clock::now();
                on_close(info);
            };
            const WSClient client = connect_or_throw(WSClient::connect(context, std::move(endpoint), std::move(callbacks)));
            run_with_deadline(context, 10s);
            if (closed) {
                EXPECT_LT(std::chrono::steady_clock::now() - *closed, 2s) << "run() kept going after the connection ended";
            }
            return rec;
        }

        static inline Certificate certificate;
        static inline std::filesystem::path ca_file;
    };

    // Connects with the current CA settings and `options` to a server that answers pings, and
    // closes as soon as the connection is open, so a clean close means TLS was set up.
    std::expected<Recorder, std::error_code> try_connect_with_current_ca_settings(const Certificate& certificate, WSOptions options = {}) {
        const LocalServer server(certificate, LocalServer::AnswerPings{});
        const IOContext context;
        Recorder rec(context);
        auto callbacks = rec.callbacks();
        callbacks.on_open = [&](const WSConnection ws) {
            ++rec.opens;
            ws.close();
        };
        auto connected = WSClient::connect(context, server.endpoint(), std::move(callbacks), std::move(options));
        if (!connected) {
            return std::unexpected(connected.error());
        }
        run_with_deadline(context, 10s);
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

    class WSSharedContextTest: public LocalServerTest {};
}

TEST_F(WSKeepAliveTest, QuietConnectionStaysOpenWhileServerAnswersPings) {
    const LocalServer server(certificate, LocalServer::AnswerPings{});
    const IOContext context;
    Recorder rec(context);
    const WSClient client = connect_or_throw(WSClient::connect(context, server.endpoint(), rec.callbacks(), {.idle_timeout = IDLE_TIMEOUT}));

    // Several idle timeouts with no messages either way; only pings and pongs flow.
    constexpr auto quiet_for = 4 * IDLE_TIMEOUT;
    const auto start = std::chrono::steady_clock::now();
    std::jthread closer([&client, quiet_for] {
        std::this_thread::sleep_for(quiet_for);
        client.close();
    });
    run_with_deadline(context, 10s);

    ASSERT_EQ(rec.closes, 1) << "timed out";
    EXPECT_EQ(rec.opens, 1);
    EXPECT_FALSE(rec.close_error) << rec.close_error.message();
    EXPECT_EQ(rec.close_info.stage, WSStage::closing);
    EXPECT_GE(std::chrono::steady_clock::now() - start, quiet_for);
}

TEST_F(WSKeepAliveTest, OpeningDoesNotWaitForADelayedAck) {
    // With Nagle's algorithm on, the upgrade request written right after the TLS handshake
    // waits for the server's delayed ACK, ~40 ms on Linux.
    for (int i = 0; i < 5; ++i) {
        const LocalServer server(certificate, LocalServer::AnswerPings{});
        const IOContext context;
        Recorder rec(context);
        std::optional<std::chrono::steady_clock::duration> open_after;
        const auto start = std::chrono::steady_clock::now();
        auto callbacks = rec.callbacks();
        callbacks.on_open = [&](const WSConnection ws) {
            open_after = std::chrono::steady_clock::now() - start;
            ws.close();
        };
        const WSClient connected = connect_or_throw(WSClient::connect(context, server.endpoint(), std::move(callbacks)));
        run_with_deadline(context, 10s);

        ASSERT_TRUE(open_after) << "did not open";
        EXPECT_LT(*open_after, 35ms);
    }
}

TEST_F(WSKeepAliveTest, UnresponsiveServerTimesOut) {
    const LocalServer server(certificate, LocalServer::Silent{});
    const IOContext context;
    Recorder rec(context);
    std::optional<std::chrono::steady_clock::time_point> opened;
    auto callbacks = rec.callbacks();
    callbacks.on_open = [&](WSConnection) {
        ++rec.opens;
        opened = std::chrono::steady_clock::now();
    };
    const WSClient client = connect_or_throw(WSClient::connect(context, server.endpoint(), std::move(callbacks), {.idle_timeout = IDLE_TIMEOUT}));

    run_with_deadline(context, 10s);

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
    const IOContext context;
    Recorder rec(context);
    const auto client = WSClient::connect(context, {.host = "localhost"}, rec.callbacks());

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
    const auto bundle = scoof::tls::ca_bundle();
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
    if (scoof::tls::ca_bundle().empty()) {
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

TEST_F(WSSharedContextTest, WebSocketHttpsAndTimersRunOnOneContext) {
    // One server keeps a WebSocket open; the other answers any HTTP request with 200 "hello".
    const LocalServer ws_server(certificate, LocalServer::AnswerPings{});
    const LocalServer https_server(certificate, LocalServer::Decline{http::status::ok, "hello"});
    const IOContext context;
    Recorder rec(context);
    std::optional<scoof::https::HttpsResult> response;
    bool timer_fired = false;

    auto https = scoof::https::HttpsClient::create(context, {.host = "localhost", .port = https_server.port()});
    ASSERT_TRUE(https) << https.error().message();
    // Closed from an HTTPS handler, outside its own callbacks, so the client itself is kept:
    // in an optional, which stays where it is.
    std::optional<WSClient> client;
    scoof::io::Timer timer;

    // Each step starts the next: open, then a timer, then a request, then the close.
    auto callbacks = rec.callbacks();
    callbacks.on_open = [&](WSConnection) {
        ++rec.opens;
        timer = context.after(10ms, [&] {
            timer_fired = true;
            https->request({.target = "/"}, [&](scoof::https::HttpsResult result, scoof::https::HttpsConnection) {
                response = std::move(result);
                client->close(); // its on_close stops the context
            });
        });
    };
    client = connect_or_throw(WSClient::connect(context, ws_server.endpoint(), std::move(callbacks)));
    run_with_deadline(context, 10s);

    EXPECT_EQ(rec.opens, 1);
    ASSERT_EQ(rec.closes, 1) << "timed out";
    EXPECT_FALSE(rec.close_error) << rec.close_error.message();
    ASSERT_TRUE(response) << "no HTTPS response";
    ASSERT_TRUE(*response) << response->error().error.message();
    EXPECT_EQ((*response)->status, 200u);
    EXPECT_EQ((*response)->body, "hello");
    EXPECT_TRUE(timer_fired);
}

TEST_F(WSSharedContextTest, DestroyedClientNeverCallsBack) {
    const LocalServer server(certificate, LocalServer::AnswerPings{});
    const IOContext context;
    Recorder rec(context);
    {
        const WSClient client = connect_or_throw(WSClient::connect(context, server.endpoint(), rec.callbacks()));
        const auto deadline = std::chrono::steady_clock::now() + 10s;
        while (rec.opens == 0 && std::chrono::steady_clock::now() < deadline) {
            static_cast<void>(context.poll());
            std::this_thread::sleep_for(1ms);
        }
        ASSERT_EQ(rec.opens, 1) << "did not open";
    }
    // The connection's last handlers run without it.
    const scoof::io::Timer stop = context.after(200ms, [&] { context.stop(); });
    run_with_deadline(context, 10s);

    EXPECT_EQ(rec.closes, 0);
    EXPECT_TRUE(rec.messages.empty());
}

TEST_F(WSSharedContextTest, ClientDestroyedBeforeTheLoopRanNeverConnects) {
    const LocalServer server(certificate, LocalServer::AnswerPings{});
    const IOContext context;
    Recorder rec(context);
    {
        const WSClient client = connect_or_throw(WSClient::connect(context, server.endpoint(), rec.callbacks()));
    }
    const scoof::io::Timer stop = context.after(100ms, [&] { context.stop(); });
    run_with_deadline(context, 10s);

    EXPECT_EQ(rec.opens, 0);
    EXPECT_EQ(rec.closes, 0);
}

TEST_F(WSSharedContextTest, ClientMayBeDestroyedFromItsOwnMessageCallback) {
    const LocalServer server(certificate, LocalServer::AnswerPings{});
    const IOContext context;
    Recorder rec(context);
    std::optional<WSClient> client;
    auto callbacks = rec.callbacks([&](WSConnection, std::string_view) {
        client.reset(); // from inside on_message, whose std::function must outlive the call
    });
    callbacks.on_open = [&](const WSConnection ws) {
        ++rec.opens;
        ws.send("echo me"); // the server does not answer; the open is the trigger below
    };
    const auto on_open = std::move(callbacks.on_open);
    callbacks.on_open = [&, on_open](const WSConnection ws) {
        on_open(ws);
        client.reset(); // from inside on_open
    };
    client = connect_or_throw(WSClient::connect(context, server.endpoint(), std::move(callbacks)));
    const scoof::io::Timer stop = context.after(300ms, [&] { context.stop(); });
    run_with_deadline(context, 10s);

    EXPECT_EQ(rec.opens, 1);
    EXPECT_EQ(rec.closes, 0); // destroyed: no on_close
    EXPECT_FALSE(client);
}

TEST_F(WSSharedContextTest, ClientMayBeReplacedFromOnClose) {
    // The reconnect pattern: when the connection ends, its client is replaced by a new one.
    const LocalServer first(certificate, LocalServer::Drop{});
    const LocalServer second(certificate, LocalServer::Close{websocket::close_code::normal, "bye"});
    const IOContext context;
    std::optional<WSClient> client;
    int closes = 0;
    std::function<void(const WSCloseInfo&)> on_close = [&](const WSCloseInfo&) {
        if (++closes == 1) {
            client = connect_or_throw(WSClient::connect(context, second.endpoint(), {.on_close = on_close}));
        } else {
            context.stop();
        }
    };
    client = connect_or_throw(WSClient::connect(context, first.endpoint(), {.on_close = on_close}));
    run_with_deadline(context, 10s);

    EXPECT_EQ(closes, 2);
}

TEST_F(WSTlsSetupTest, ClientsWithTheSameCaSettingsShareOneTlsContext) {
    asio::io_context io;
    auto& cache = asio::use_service<scoof::tls::TlsCache>(io);
    const auto pinned = cache.get(certificate.cert_pem);
    ASSERT_TRUE(pinned);
    EXPECT_EQ(*cache.get(certificate.cert_pem), *pinned); // the same context, not another
    EXPECT_NE(*cache.get(make_localhost_certificate().cert_pem), *pinned);

    // A failure is not kept: each attempt tries again, and fails again here.
    EXPECT_FALSE(cache.get("not a certificate"));
    EXPECT_FALSE(cache.get("not a certificate"));
    EXPECT_EQ(&asio::use_service<scoof::tls::TlsCache>(io), &cache); // one per io_context
}

TEST(WSStageTest, NamesEachStage) {
    EXPECT_EQ(to_string(WSStage::ws_handshake), "WebSocket handshake");
    EXPECT_EQ(to_string(WSStage::closing), "closing");
}
