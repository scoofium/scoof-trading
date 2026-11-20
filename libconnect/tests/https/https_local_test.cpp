// Tests for HttpsClient against a local TLS HTTP server, so they need no internet access.
// The server's certificate is made at startup and trusted through SSL_CERT_FILE, which the
// client honours.

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <stop_token>
#include <string>
#include <thread>
#include <utility>
#include <variant>
#include <vector>

#include <gtest/gtest.h>

#include <boost/asio/ip/tcp.hpp>
#include <boost/asio/ssl.hpp>
#include <boost/asio/write.hpp>
#include <boost/beast/core.hpp>
#include <boost/beast/http.hpp>
#include <boost/beast/ssl.hpp>

#include "connect/https/HttpsClient.h"
#include "connect/https/error/HttpsStage.h"
#include "connect/https/message/HttpMethod.h"
#include "connect/io/IOContext.h"
#include "connect/io/Timer.h"
#include "HttpTestServer.h"
#include "tls_test_utils.h"

namespace {
    namespace asio = boost::asio;
    namespace beast = boost::beast;
    namespace http = beast::http;
    namespace ssl = asio::ssl;
    using tcp = asio::ip::tcp;
    using boost::system::error_code;

    using scoof::io::IOContext;
    using scoof::https::HttpMethod;
    using scoof::https::HttpsClient;
    using scoof::https::HttpsEndpoint;
    using scoof::https::HttpsHeader;
    using scoof::https::HttpsOptions;
    using scoof::https::HttpsRequest;
    using scoof::https::HttpsResponse;
    using scoof::https::HttpsConnection;
    using scoof::https::HttpsResult;
    using scoof::https::HttpsStage;
    using scoof::https::errc;
    using scoof::test::Certificate;
    using scoof::test::ScopedEnv;
    using scoof::test::listen_on_loopback;
    using scoof::test::make_localhost_certificate;
    using scoof::test::process_id;
    using scoof::test::set_env;
    using scoof::test::unset_env;
    using namespace std::chrono_literals;

    // A request as the server received it.
    struct Received final {
        std::string method;
        std::string target;
        std::string body;
        std::vector<HttpsHeader> headers;

        [[nodiscard]]
        std::vector<std::string> values(const std::string_view name) const {
            std::vector<std::string> result;
            for (const auto& header: headers) {
                if (beast::iequals(header.name, name)) {
                    result.push_back(header.value);
                }
            }
            return result;
        }
    };

    // A TLS HTTP server on the loopback addresses, on its own thread, that answers each request
    // as its script says.
    class LocalServer final {
    public:
        // Answers, keeping the connection open unless `close` (sent as Connection: close) or
        // `drop` (closed after the response without saying so, as a server dropping an idle
        // kept-alive connection does).
        struct Respond final {
            unsigned status = 200;
            std::string body{};
            std::vector<HttpsHeader> headers{};
            bool close = false;
            bool drop = false;
            bool chunked = false; // sent with Transfer-Encoding: chunked instead of Content-Length
        };
        // Writes `bytes` as they are, then closes the connection, with a TLS close_notify first if
        // `shutdown`, as a server that marks the end of a body by closing does.
        struct Raw final {
            std::string bytes;
            bool shutdown = false;
        };
        // Closes the connection without answering.
        struct Drop final {};
        // Never answers.
        struct Hang final {};
        using Reply = std::variant<Respond, Raw, Drop, Hang>;
        using Script = std::function<Reply(const Received&)>;

        LocalServer(const Certificate& certificate, Script script):
            _script(std::move(script)),
            _tls(ssl::context::tls_server) {
            _tls.use_certificate_chain(asio::buffer(certificate.cert_pem));
            _tls.use_private_key(asio::buffer(certificate.key_pem), ssl::context::pem);
            auto loopback = listen_on_loopback(_io);
            _acceptors = std::move(loopback.acceptors);
            _port = loopback.port;
            for (auto& acceptor: _acceptors) {
                accept(acceptor);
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
        HttpsEndpoint endpoint() const {
            return {.host = "localhost", .port = port()};
        }

        [[nodiscard]]
        int connections() const {
            return _connections.load();
        }

        [[nodiscard]]
        std::vector<Received> received() const {
            const std::scoped_lock lock(_mutex);
            return _received;
        }

    private:
        struct Connection final {
            Connection(tcp::socket socket, ssl::context& tls):
                stream(std::move(socket), tls) {}

            beast::ssl_stream<beast::tcp_stream> stream;
            beast::flat_buffer buffer;
            http::request<http::string_body> request;
            http::response<http::string_body> response;
        };
        using ConnectionPtr = std::shared_ptr<Connection>;

        void accept(tcp::acceptor& acceptor) {
            acceptor.async_accept([this, &acceptor](const error_code ec, tcp::socket socket) {
                if (ec) {
                    return;
                }
                ++_connections;
                auto connection = std::make_shared<Connection>(std::move(socket), _tls);
                _open.push_back(connection); // kept, so a hanging connection stays open
                connection->stream.async_handshake(ssl::stream_base::server, [this, connection](const error_code handshake_ec) {
                    if (!handshake_ec) {
                        read(connection);
                    }
                });
                accept(acceptor);
            });
        }

        void read(const ConnectionPtr& connection) {
            connection->request = {};
            http::async_read(connection->stream, connection->buffer, connection->request, [this, connection](const error_code ec, std::size_t) {
                if (!ec) {
                    answer(connection);
                }
            });
        }

        void answer(const ConnectionPtr& connection) {
            const auto& request = connection->request;
            Received received{
                .method = std::string(request.method_string()),
                .target = std::string(request.target()),
                .body = request.body(),
                .headers = {},
            };
            for (const auto& field: request) {
                received.headers.push_back({std::string(field.name_string()), std::string(field.value())});
            }
            {
                const std::scoped_lock lock(_mutex);
                _received.push_back(received);
            }

            const auto reply = _script(received);
            if (std::holds_alternative<Drop>(reply)) {
                return drop(connection);
            }
            if (const auto* raw = std::get_if<Raw>(&reply)) {
                return write_raw(connection, *raw);
            }
            const auto* respond = std::get_if<Respond>(&reply);
            if (respond == nullptr) {
                return; // Hang
            }

            auto& response = connection->response;
            response = {static_cast<http::status>(respond->status), request.version()};
            for (const auto& [name, value]: respond->headers) {
                response.insert(name, value);
            }
            response.body() = respond->body;
            response.keep_alive(!respond->close);
            if (request.method() == http::verb::head) {
                response.content_length(respond->body.size());
                response.body().clear(); // the header says how long the body would be
            } else if (respond->chunked) {
                response.chunked(true);
            } else {
                response.prepare_payload();
            }

            const bool drop_after = respond->close || respond->drop;
            http::async_write(connection->stream, response, [this, connection, drop_after](const error_code ec, std::size_t) {
                if (ec || drop_after) {
                    return drop(connection);
                }
                read(connection);
            });
        }

        static void write_raw(const ConnectionPtr& connection, const Raw& raw) {
            auto bytes = std::make_shared<std::string>(raw.bytes);
            asio::async_write(connection->stream, asio::buffer(*bytes), [connection, bytes, shutdown = raw.shutdown](const error_code ec, std::size_t) {
                if (ec || !shutdown) {
                    return drop(connection);
                }
                connection->stream.async_shutdown([connection](error_code) { drop(connection); });
            });
        }

        static void drop(const ConnectionPtr& connection) {
            error_code ignored;
            beast::get_lowest_layer(connection->stream).socket().close(ignored);
        }

        Script _script;
        asio::io_context _io;
        ssl::context _tls;
        std::vector<tcp::acceptor> _acceptors;
        asio::ip::port_type _port{};
        std::vector<ConnectionPtr> _open;
        std::atomic<int> _connections{0};
        mutable std::mutex _mutex;
        std::vector<Received> _received;
        std::jthread _thread; // last, so it is joined before the rest is destroyed
    };

    // Responds 200 with the request's body as the body.
    LocalServer::Reply echo_body(const Received& request) {
        return LocalServer::Respond{.body = request.body};
    }

    // Responds 200 with the request's target as the body.
    LocalServer::Reply echo_target(const Received& request) {
        return LocalServer::Respond{.body = request.target};
    }

    // Runs `context` until it is stopped, or for at most `deadline`.
    void run_with_deadline(const IOContext& context, const std::chrono::milliseconds deadline = 10s) {
        std::jthread watchdog([&context, deadline](const std::stop_token& stop) {
            std::mutex mutex;
            std::condition_variable_any cv;
            std::unique_lock lock(mutex);
            if (!cv.wait_for(lock, stop, deadline, [&stop] { return stop.stop_requested(); })) {
                context.stop();
            }
        });
        context.run();
    }

    HttpsClient create_or_throw(const IOContext& context, HttpsEndpoint endpoint, HttpsOptions options = {}) {
        auto client = HttpsClient::create(context, std::move(endpoint), std::move(options));
        if (!client) {
            throw std::system_error(client.error());
        }
        return std::move(*client);
    }

    // A client with a context of its own, whose close() also stops the context once the close
    // has run: most tests here run the loop until they close the client.
    class TestClient final {
    public:
        explicit TestClient(HttpsEndpoint endpoint, HttpsOptions options = {}):
            _context(std::make_unique<IOContext>()),
            _client(create_or_throw(*_context, std::move(endpoint), std::move(options))) {}

        void request(HttpsRequest request, scoof::https::HttpsHandler handler) const {
            _client.request(std::move(request), std::move(handler));
        }

        void close() const {
            _client.close();
            // Queued after the close, which so runs first even when called from another thread,
            // and then queued once more, so that what the same handler queues after close(),
            // such as the failure of a request made after it, runs before the loop stops.
            _context->post([context = _context.get()] {
                context->post([context] { context->stop(); });
            });
        }

        [[nodiscard]]
        std::size_t poll() const {
            return _context->poll();
        }

        [[nodiscard]]
        const IOContext& context() const noexcept {
            return *_context;
        }

    private:
        std::unique_ptr<IOContext> _context; // first, so that it outlives the client
        HttpsClient _client;
    };

    TestClient create_or_throw(HttpsEndpoint endpoint, HttpsOptions options = {}) {
        return TestClient(std::move(endpoint), std::move(options));
    }

    void run_with_deadline(const TestClient& client, const std::chrono::milliseconds deadline = 10s) {
        run_with_deadline(client.context(), deadline);
    }

    // Makes all `requests` at once, runs until every one has completed, then closes.
    std::vector<HttpsResult> request_all(HttpsEndpoint endpoint, std::vector<HttpsRequest> requests, HttpsOptions options = {}) {
        const auto client = create_or_throw(std::move(endpoint), std::move(options));
        std::vector<HttpsResult> results;
        const auto count = requests.size();
        for (auto& request: requests) {
            client.request(std::move(request), [&results, &client, count](HttpsResult result, HttpsConnection) {
                results.push_back(std::move(result));
                if (results.size() == count) {
                    client.close();
                }
            });
        }
        run_with_deadline(client);
        return results;
    }

    // Makes the requests one after another, each from the handler of the one before, or `pause`
    // after it.
    std::vector<HttpsResult> request_in_turn(HttpsEndpoint endpoint, std::vector<HttpsRequest> requests, HttpsOptions options = {},
                                             const std::chrono::milliseconds pause = 0ms) {
        const auto client = create_or_throw(std::move(endpoint), std::move(options));
        std::vector<HttpsResult> results;
        scoof::io::Timer timer;
        std::function<void()> next = [&] {
            if (results.size() == requests.size()) {
                return client.close();
            }
            client.request(requests[results.size()], [&](HttpsResult result, HttpsConnection) {
                results.push_back(std::move(result));
                if (pause == 0ms || results.size() == requests.size()) {
                    return next();
                }
                timer = client.context().after(pause, [&] { next(); });
            });
        };
        next();
        run_with_deadline(client);
        return results;
    }

    HttpsResponse expect_response(const HttpsResult& result) {
        if (!result) {
            ADD_FAILURE() << "request failed: " << result.error().error.message() << " (" << result.error().cause.message() << ")";
            return {};
        }
        return *result;
    }

    // Trusts the local server's certificate for the whole suite.
    class HttpsLocalTest: public testing::Test {
    protected:
        static void SetUpTestSuite() {
            certificate = make_localhost_certificate();
            ca_file = std::filesystem::temp_directory_path() / ("https_local_test_" + std::to_string(process_id()) + ".pem");
            std::ofstream(ca_file) << certificate.cert_pem;
            set_env("SSL_CERT_FILE", ca_file.string());
        }

        static void TearDownTestSuite() {
            unset_env("SSL_CERT_FILE");
            std::error_code ignored;
            std::filesystem::remove(ca_file, ignored);
        }

        static inline Certificate certificate;
        static inline std::filesystem::path ca_file;
    };
}

TEST(HttpsResponseTest, HeaderLookupIgnoresCase) {
    const HttpsResponse response{.status = 200, .headers = {{"Content-Type", "text/plain"}, {"X-Twice", "1"}, {"x-twice", "2"}}};
    EXPECT_EQ(response.header("content-type"), "text/plain");
    EXPECT_EQ(response.header("X-TWICE"), "1");
    EXPECT_EQ(response.header("Missing"), std::nullopt);
}

TEST_F(HttpsLocalTest, GetReturnsStatusHeadersAndBody) {
    const LocalServer server(certificate, [](const Received&) {
        return LocalServer::Respond{.body = "hello", .headers = {{"X-Test", "yes"}}};
    });
    const auto results = request_all(server.endpoint(), {{.target = "/path?q=1"}});

    ASSERT_EQ(results.size(), 1u);
    const auto response = expect_response(results[0]);
    EXPECT_EQ(response.status, 200u);
    EXPECT_EQ(response.body, "hello");
    EXPECT_EQ(response.header("x-test"), "yes");

    const auto received = server.received();
    ASSERT_EQ(received.size(), 1u);
    EXPECT_EQ(received[0].method, "GET");
    EXPECT_EQ(received[0].target, "/path?q=1");
    EXPECT_EQ(received[0].values("Host"), std::vector<std::string>{"localhost:" + server.port()});
    EXPECT_EQ(received[0].values("User-Agent"), std::vector<std::string>{"scoof"});
}

TEST_F(HttpsLocalTest, PostSendsHeadersAndBody) {
    const LocalServer server(certificate, [](const Received&) { return LocalServer::Respond{.status = 201}; });
    const auto results = request_all(server.endpoint(), {{
        .method = HttpMethod::post,
        .target = "/orders",
        .headers = {{"Content-Type", "application/json"}, {"X-Api-Key", "k"}},
        .body = R"({"qty":1})",
    }});

    ASSERT_EQ(results.size(), 1u);
    EXPECT_EQ(expect_response(results[0]).status, 201u);

    const auto received = server.received();
    ASSERT_EQ(received.size(), 1u);
    EXPECT_EQ(received[0].method, "POST");
    EXPECT_EQ(received[0].body, R"({"qty":1})");
    EXPECT_EQ(received[0].values("Content-Type"), std::vector<std::string>{"application/json"});
    EXPECT_EQ(received[0].values("X-Api-Key"), std::vector<std::string>{"k"});
    EXPECT_EQ(received[0].values("Content-Length"), std::vector<std::string>{"9"});
}

TEST_F(HttpsLocalTest, RequestHeadersReplaceTheDefaults) {
    const LocalServer server(certificate, echo_target);
    const auto results = request_all(server.endpoint(), {{.headers = {{"user-agent", "custom"}, {"Host", "example.com"}}}});

    ASSERT_EQ(results.size(), 1u);
    expect_response(results[0]);
    const auto received = server.received();
    ASSERT_EQ(received.size(), 1u);
    EXPECT_EQ(received[0].values("User-Agent"), std::vector<std::string>{"custom"});
    EXPECT_EQ(received[0].values("Host"), std::vector<std::string>{"example.com"});
}

TEST_F(HttpsLocalTest, ErrorStatusIsAResponse) {
    const LocalServer server(certificate, [](const Received&) { return LocalServer::Respond{.status = 404, .body = "no such symbol"}; });
    const auto results = request_all(server.endpoint(), {{.target = "/missing"}});

    ASSERT_EQ(results.size(), 1u);
    const auto response = expect_response(results[0]);
    EXPECT_EQ(response.status, 404u);
    EXPECT_EQ(response.body, "no such symbol");
}

TEST_F(HttpsLocalTest, QueuedRequestsCompleteInOrderOverOneConnection) {
    const LocalServer server(certificate, echo_target);
    const auto results = request_all(server.endpoint(), {{.target = "/1"}, {.target = "/2"}, {.target = "/3"}});

    ASSERT_EQ(results.size(), 3u);
    EXPECT_EQ(expect_response(results[0]).body, "/1");
    EXPECT_EQ(expect_response(results[1]).body, "/2");
    EXPECT_EQ(expect_response(results[2]).body, "/3");
    EXPECT_EQ(server.connections(), 1);
}

TEST_F(HttpsLocalTest, ConnectionCloseOpensANewConnection) {
    const LocalServer server(certificate, [](const Received& request) { return LocalServer::Respond{.body = request.target, .close = true}; });
    const auto results = request_in_turn(server.endpoint(), {{.target = "/1"}, {.target = "/2"}});

    ASSERT_EQ(results.size(), 2u);
    EXPECT_EQ(expect_response(results[0]).body, "/1");
    EXPECT_EQ(expect_response(results[1]).body, "/2");
    EXPECT_EQ(server.connections(), 2);
}

TEST_F(HttpsLocalTest, IdempotentRequestIsRetriedWhenTheKeptAliveConnectionIsDroppedAsItGoesOut) {
    // The connection is still open when the request goes out; the server drops it on reading
    // the request, as one closing an idle connection just then would, and answers the retry.
    std::atomic<int> seen{0};
    const LocalServer server(certificate, [&seen](const Received& request) -> LocalServer::Reply {
        if (++seen == 2) {
            return LocalServer::Drop{};
        }
        return LocalServer::Respond{.body = request.target};
    });
    const auto results = request_in_turn(server.endpoint(), {{.target = "/1"}, {.method = HttpMethod::delete_, .target = "/2"}});

    ASSERT_EQ(results.size(), 2u);
    EXPECT_EQ(expect_response(results[0]).body, "/1");
    EXPECT_EQ(expect_response(results[1]).body, "/2");
    EXPECT_EQ(server.connections(), 2);
    EXPECT_EQ(server.received().size(), 3u);
}

TEST_F(HttpsLocalTest, PostIsNotRetriedWhenTheKeptAliveConnectionIsDroppedAsItGoesOut) {
    std::atomic<int> seen{0};
    const LocalServer server(certificate, [&seen](const Received& request) -> LocalServer::Reply {
        if (++seen == 2) {
            return LocalServer::Drop{};
        }
        return LocalServer::Respond{.body = request.target};
    });
    const auto results = request_in_turn(server.endpoint(), {{.target = "/1"}, {.method = HttpMethod::post, .target = "/order"}});

    ASSERT_EQ(results.size(), 2u);
    expect_response(results[0]);
    ASSERT_FALSE(results[1]);
    EXPECT_EQ(results[1].error().error, errc::connection_lost) << results[1].error().cause.message();
    EXPECT_TRUE(results[1].error().stage == HttpsStage::write || results[1].error().stage == HttpsStage::read);
    EXPECT_EQ(server.received().size(), 2u) << "received once, and not again";
}

TEST_F(HttpsLocalTest, APostAfterTheServerClosedTheIdleConnectionGoesOutOnANewOne) {
    // As a venue's server closes a connection left idle: the POST that follows, which could not
    // be retried, must not be written to it.
    const LocalServer server(certificate, [](const Received& request) {
        return LocalServer::Respond{.body = request.target, .drop = request.target == "/1"};
    });
    const auto results = request_in_turn(server.endpoint(), {{.target = "/1"}, {.method = HttpMethod::post, .target = "/order"}}, {}, 200ms);

    ASSERT_EQ(results.size(), 2u);
    EXPECT_EQ(expect_response(results[0]).body, "/1");
    EXPECT_EQ(expect_response(results[1]).body, "/order");
    EXPECT_EQ(server.connections(), 2);
    EXPECT_EQ(server.received().size(), 2u);
}

TEST_F(HttpsLocalTest, APostAfterTheServersCloseNotifyGoesOutOnANewOne) {
    // A TLS close_notify, then the end of the stream, after a response that kept the connection.
    const LocalServer server(certificate, [](const Received& request) -> LocalServer::Reply {
        if (request.target == "/1") {
            return LocalServer::Raw{.bytes = "HTTP/1.1 200 OK\r\nContent-Length: 2\r\n\r\n/1", .shutdown = true};
        }
        return LocalServer::Respond{.body = request.target};
    });
    const auto results = request_in_turn(server.endpoint(), {{.target = "/1"}, {.method = HttpMethod::post, .target = "/order"}}, {}, 200ms);

    ASSERT_EQ(results.size(), 2u);
    EXPECT_EQ(expect_response(results[0]).body, "/1");
    EXPECT_EQ(expect_response(results[1]).body, "/order");
    EXPECT_EQ(server.connections(), 2);
}

TEST_F(HttpsLocalTest, AnOpenKeptAliveConnectionIsUsedAgainAfterAPause) {
    const LocalServer server(certificate, echo_target);
    const auto results = request_in_turn(server.endpoint(), {{.target = "/1"}, {.method = HttpMethod::post, .target = "/order"}}, {}, 200ms);

    ASSERT_EQ(results.size(), 2u);
    EXPECT_EQ(expect_response(results[1]).body, "/order");
    EXPECT_EQ(server.connections(), 1);
}

TEST_F(HttpsLocalTest, DropOnAFreshConnectionIsNotRetried) {
    const LocalServer server(certificate, [](const Received&) { return LocalServer::Drop{}; });
    const auto results = request_all(server.endpoint(), {{.target = "/"}});

    ASSERT_EQ(results.size(), 1u);
    ASSERT_FALSE(results[0]);
    EXPECT_EQ(results[0].error().error, errc::connection_lost) << results[0].error().cause.message();
    EXPECT_EQ(results[0].error().stage, HttpsStage::read);
    EXPECT_EQ(server.received().size(), 1u);
}

TEST_F(HttpsLocalTest, HeadResponseHasNoBody) {
    const LocalServer server(certificate, [](const Received& request) { return LocalServer::Respond{.body = "body of " + request.target}; });
    // The GET after it shows the HEAD response was not read as having a body.
    const auto results = request_all(server.endpoint(), {{.method = HttpMethod::head, .target = "/a"}, {.target = "/b"}});

    ASSERT_EQ(results.size(), 2u);
    const auto head = expect_response(results[0]);
    EXPECT_EQ(head.status, 200u);
    EXPECT_EQ(head.body, "");
    EXPECT_EQ(head.header("Content-Length"), "10");
    EXPECT_EQ(expect_response(results[1]).body, "body of /b");
    EXPECT_EQ(server.connections(), 1);
}

TEST_F(HttpsLocalTest, SlowResponseTimesOut) {
    const LocalServer server(certificate, [](const Received&) { return LocalServer::Hang{}; });
    const auto start = std::chrono::steady_clock::now();
    const auto results = request_all(server.endpoint(), {{.target = "/"}}, {.request_timeout = 300ms});

    ASSERT_EQ(results.size(), 1u);
    ASSERT_FALSE(results[0]);
    EXPECT_EQ(results[0].error().error, errc::timeout) << results[0].error().cause.message();
    EXPECT_EQ(results[0].error().stage, HttpsStage::read);
    EXPECT_LT(std::chrono::steady_clock::now() - start, 3s);
}

TEST_F(HttpsLocalTest, TooLargeResponseFails) {
    const LocalServer server(certificate, [](const Received&) { return LocalServer::Respond{.body = std::string(4096, 'x')}; });
    const auto results = request_all(server.endpoint(), {{.target = "/"}}, {.max_response_size = 1024});

    ASSERT_EQ(results.size(), 1u);
    ASSERT_FALSE(results[0]);
    EXPECT_EQ(results[0].error().error, errc::response_too_large) << results[0].error().cause.message();
}

TEST_F(HttpsLocalTest, UntrustedCertificateFailsTls) {
    // The certificate names only "localhost", so it does not match the address.
    const LocalServer server(certificate, echo_target);
    const auto results = request_all({.host = "127.0.0.1", .port = server.port()}, {{.target = "/"}});

    ASSERT_EQ(results.size(), 1u);
    ASSERT_FALSE(results[0]);
    EXPECT_EQ(results[0].error().error, errc::tls_failed) << results[0].error().cause.message();
    EXPECT_EQ(results[0].error().stage, HttpsStage::tls_handshake);
    EXPECT_TRUE(results[0].error().cause);
}

TEST_F(HttpsLocalTest, RefusedConnectionFailsConnect) {
    std::string port;
    {
        // A port that was free a moment ago, so nothing listens on it.
        asio::io_context io;
        const tcp::acceptor acceptor(io, {asio::ip::make_address("127.0.0.1"), 0});
        port = std::to_string(acceptor.local_endpoint().port());
    }
    const auto results = request_all({.host = "localhost", .port = port}, {{.target = "/"}});

    ASSERT_EQ(results.size(), 1u);
    ASSERT_FALSE(results[0]);
    EXPECT_EQ(results[0].error().error, errc::connect_failed) << results[0].error().cause.message();
    EXPECT_EQ(results[0].error().stage, HttpsStage::connect);
}

TEST_F(HttpsLocalTest, CloseAbortsTheRequestInFlightAndTheQueuedOnes) {
    const LocalServer server(certificate, [](const Received&) { return LocalServer::Hang{}; });
    const auto client = create_or_throw(server.endpoint());
    std::vector<HttpsResult> results;
    for (const char* target: {"/1", "/2"}) {
        client.request({.target = target}, [&results](HttpsResult result, HttpsConnection) { results.push_back(std::move(result)); });
    }
    std::jthread closer([&client, &server] {
        while (server.received().empty()) {
            std::this_thread::sleep_for(10ms);
        }
        client.close();
    });
    run_with_deadline(client);

    ASSERT_EQ(results.size(), 2u);
    ASSERT_FALSE(results[0]);
    EXPECT_EQ(results[0].error().error, errc::aborted);
    EXPECT_EQ(results[0].error().stage, HttpsStage::read);
    ASSERT_FALSE(results[1]);
    EXPECT_EQ(results[1].error().error, errc::aborted);
    EXPECT_EQ(results[1].error().stage, HttpsStage::queued);
}

TEST_F(HttpsLocalTest, RequestAfterCloseFailsAtOnce) {
    const LocalServer server(certificate, echo_target);
    const auto client = create_or_throw(server.endpoint());
    std::optional<HttpsResult> after_close;
    client.request({.target = "/"}, [&](HttpsResult, HttpsConnection) {
        client.close();
        client.request({.target = "/late"}, [&](HttpsResult result, HttpsConnection) { after_close = std::move(result); });
    });
    run_with_deadline(client);

    ASSERT_TRUE(after_close);
    ASSERT_FALSE(*after_close);
    EXPECT_EQ(after_close->error().error, errc::aborted);
    EXPECT_EQ(after_close->error().stage, HttpsStage::queued);
    EXPECT_EQ(server.received().size(), 1u);
}

TEST_F(HttpsLocalTest, RequestsFromAnotherThreadCompleteInOrder) {
    const LocalServer server(certificate, echo_target);
    const auto client = create_or_throw(server.endpoint());
    constexpr int count = 20;
    std::vector<std::string> bodies;
    std::jthread producer([&client, &bodies] {
        for (int i = 0; i < count; ++i) {
            client.request({.target = "/" + std::to_string(i)}, [&client, &bodies](HttpsResult result, HttpsConnection) {
                bodies.push_back(result ? result->body : "error: " + result.error().error.message());
                if (bodies.size() == count) {
                    client.close();
                }
            });
        }
    });
    run_with_deadline(client); // waits for requests between them, until close()

    ASSERT_EQ(bodies.size(), static_cast<std::size_t>(count));
    for (int i = 0; i < count; ++i) {
        EXPECT_EQ(bodies[i], "/" + std::to_string(i));
    }
    EXPECT_EQ(server.connections(), 1);
}

TEST_F(HttpsLocalTest, PinnedCertificateIsTrustedInsteadOfCaStore) {
    // SSL_CERT_FILE would fail the setup, so succeeding shows it was ignored.
    const ScopedEnv env("SSL_CERT_FILE", (std::filesystem::temp_directory_path() / "https_local_test_missing.pem").string());
    const LocalServer server(certificate, echo_target);
    const auto results = request_all(server.endpoint(), {{.target = "/pinned"}}, {.ca_certificates = certificate.cert_pem});

    ASSERT_EQ(results.size(), 1u);
    EXPECT_EQ(expect_response(results[0]).body, "/pinned");
}

TEST_F(HttpsLocalTest, FailedTlsSetupReturnsError) {
    const ScopedEnv env("SSL_CERT_FILE", (std::filesystem::temp_directory_path() / "https_local_test_missing.pem").string());
    const IOContext context;
    const auto client = HttpsClient::create(context, {.host = "localhost"});

    ASSERT_FALSE(client);
    EXPECT_EQ(client.error(), errc::ca_file_not_found) << client.error().message();
}

// ---- Error codes and request helpers ------------------------------------------------------------

TEST(HttpsErrorTest, EveryCodeHasAMessage) {
    EXPECT_STREQ(scoof::https::https_category().name(), "scoof.https");
    for (auto e = static_cast<int>(errc::resolve_failed); e <= static_cast<int>(errc::ca_certificates_invalid); ++e) {
        const std::error_code code = static_cast<errc>(e);
        EXPECT_FALSE(code.message().empty()) << e;
        EXPECT_EQ(&code.category(), &scoof::https::https_category());
    }
}

TEST(HttpsRequestTest, OnlySafeToRepeatMethodsAreIdempotent) {
    static_assert(scoof::https::is_idempotent(HttpMethod::get));
    static_assert(scoof::https::is_idempotent(HttpMethod::head));
    static_assert(scoof::https::is_idempotent(HttpMethod::put));
    static_assert(scoof::https::is_idempotent(HttpMethod::delete_));
    static_assert(!scoof::https::is_idempotent(HttpMethod::post));
    static_assert(!scoof::https::is_idempotent(HttpMethod::patch));
}

// ---- Response framing ---------------------------------------------------------------------------

TEST_F(HttpsLocalTest, ChunkedResponseIsReassembled) {
    const LocalServer server(certificate, [](const Received&) { return LocalServer::Respond{.body = std::string(100'000, 'c'), .chunked = true}; });
    const auto results = request_all(server.endpoint(), {{.target = "/"}, {.target = "/again"}});

    ASSERT_EQ(results.size(), 2u);
    const auto response = expect_response(results[0]);
    EXPECT_EQ(response.body, std::string(100'000, 'c'));
    EXPECT_EQ(response.header("Transfer-Encoding"), "chunked");
    EXPECT_EQ(expect_response(results[1]).body.size(), 100'000u);
    EXPECT_EQ(server.connections(), 1);
}

TEST_F(HttpsLocalTest, BodyEndedByClosingTheConnectionIsReadWhole) {
    const LocalServer server(certificate, [](const Received&) {
        return LocalServer::Raw{.bytes = "HTTP/1.1 200 OK\r\nConnection: close\r\n\r\nuntil the end", .shutdown = true};
    });
    const auto results = request_all(server.endpoint(), {{.target = "/"}});

    ASSERT_EQ(results.size(), 1u);
    EXPECT_EQ(expect_response(results[0]).body, "until the end");
}

TEST_F(HttpsLocalTest, InvalidResponseIsAProtocolError) {
    const LocalServer server(certificate, [](const Received&) { return LocalServer::Raw{.bytes = "SPDY/9 banana\r\n\r\n"}; });
    const auto results = request_all(server.endpoint(), {{.target = "/"}});

    ASSERT_EQ(results.size(), 1u);
    ASSERT_FALSE(results[0]);
    EXPECT_EQ(results[0].error().error, errc::protocol_error) << results[0].error().cause.message();
    EXPECT_EQ(results[0].error().stage, HttpsStage::read);
}

TEST_F(HttpsLocalTest, TruncatedBodyIsLostAndNotRetried) {
    // Part of the response arrived, so the server got the request: a GET is not retried either.
    const LocalServer server(certificate, [](const Received& request) -> LocalServer::Reply {
        if (request.target == "/1") {
            return LocalServer::Respond{.body = "ok"};
        }
        return LocalServer::Raw{.bytes = "HTTP/1.1 200 OK\r\nContent-Length: 100\r\n\r\nonly ten.."};
    });
    const auto results = request_in_turn(server.endpoint(), {{.target = "/1"}, {.target = "/2"}});

    ASSERT_EQ(results.size(), 2u);
    expect_response(results[0]);
    ASSERT_FALSE(results[1]);
    EXPECT_EQ(results[1].error().error, errc::connection_lost) << results[1].error().cause.message();
    EXPECT_EQ(results[1].error().stage, HttpsStage::read);
    EXPECT_EQ(server.received().size(), 2u);
}

TEST_F(HttpsLocalTest, ResponseAtTheSizeLimitIsAccepted) {
    const LocalServer server(certificate, [](const Received&) { return LocalServer::Respond{.body = std::string(1024, 'x')}; });
    const auto results = request_all(server.endpoint(), {{.target = "/"}}, {.max_response_size = 1024});

    ASSERT_EQ(results.size(), 1u);
    EXPECT_EQ(expect_response(results[0]).body.size(), 1024u);
}

TEST_F(HttpsLocalTest, RepeatedResponseHeadersAreKeptInOrder) {
    const LocalServer server(certificate, [](const Received&) {
        return LocalServer::Respond{.headers = {{"Set-Cookie", "a=1"}, {"X-Other", "x"}, {"Set-Cookie", "b=2"}}};
    });
    const auto results = request_all(server.endpoint(), {{.target = "/"}});

    ASSERT_EQ(results.size(), 1u);
    std::vector<std::string> cookies;
    for (const auto& [name, value]: expect_response(results[0]).headers) {
        if (name == "Set-Cookie") {
            cookies.push_back(value);
        }
    }
    EXPECT_EQ(cookies, (std::vector<std::string>{"a=1", "b=2"}));
}

TEST_F(HttpsLocalTest, RedirectIsReturnedNotFollowed) {
    const LocalServer server(certificate, [](const Received&) { return LocalServer::Respond{.status = 302, .headers = {{"Location", "/elsewhere"}}}; });
    const auto results = request_all(server.endpoint(), {{.target = "/"}});

    ASSERT_EQ(results.size(), 1u);
    const auto response = expect_response(results[0]);
    EXPECT_EQ(response.status, 302u);
    EXPECT_EQ(response.header("Location"), "/elsewhere");
    EXPECT_EQ(server.received().size(), 1u);
}

// ---- Request encoding ---------------------------------------------------------------------------

TEST_F(HttpsLocalTest, LargeBodiesGoBothWays) {
    const LocalServer server(certificate, echo_body);
    std::string body(1 << 20, '\0');
    for (std::size_t i = 0; i < body.size(); ++i) {
        body[i] = static_cast<char>('a' + i % 26);
    }
    const auto results = request_all(server.endpoint(), {{.method = HttpMethod::put, .target = "/blob", .body = body}});

    ASSERT_EQ(results.size(), 1u);
    EXPECT_EQ(expect_response(results[0]).body, body);
}

TEST_F(HttpsLocalTest, ContentLengthIsSentForBodiesOnly) {
    const LocalServer server(certificate, echo_target);
    const auto results = request_all(server.endpoint(), {{.target = "/get"}, {.method = HttpMethod::post, .target = "/empty-post"}});

    ASSERT_EQ(results.size(), 2u);
    const auto received = server.received();
    ASSERT_EQ(received.size(), 2u);
    EXPECT_TRUE(received[0].values("Content-Length").empty());
    EXPECT_EQ(received[1].values("Content-Length"), std::vector<std::string>{"0"});
}

TEST_F(HttpsLocalTest, RepeatedRequestHeadersAreAllSent) {
    const LocalServer server(certificate, echo_target);
    const auto results = request_all(server.endpoint(), {{.headers = {{"X-Tag", "one"}, {"X-Tag", "two"}}}});

    ASSERT_EQ(results.size(), 1u);
    const auto received = server.received();
    ASSERT_EQ(received.size(), 1u);
    EXPECT_EQ(received[0].values("X-Tag"), (std::vector<std::string>{"one", "two"}));
}

TEST_F(HttpsLocalTest, EmptyUserAgentOptionSendsNone) {
    const LocalServer server(certificate, echo_target);
    const auto results = request_all(server.endpoint(), {{.target = "/"}}, {.user_agent = ""});

    ASSERT_EQ(results.size(), 1u);
    const auto received = server.received();
    ASSERT_EQ(received.size(), 1u);
    EXPECT_TRUE(received[0].values("User-Agent").empty());
}

// ---- Failures and retries -----------------------------------------------------------------------

TEST_F(HttpsLocalTest, FailedRequestDoesNotFailTheQueuedOnes) {
    const LocalServer server(certificate, [](const Received& request) -> LocalServer::Reply {
        if (request.target == "/hang") {
            return LocalServer::Hang{};
        }
        return echo_target(request);
    });
    const auto results = request_all(server.endpoint(), {{.target = "/hang"}, {.target = "/next"}}, {.request_timeout = 300ms});

    ASSERT_EQ(results.size(), 2u);
    ASSERT_FALSE(results[0]);
    EXPECT_EQ(results[0].error().error, errc::timeout);
    EXPECT_EQ(expect_response(results[1]).body, "/next");
    EXPECT_EQ(server.connections(), 2); // the timed-out connection is not reused
}

TEST_F(HttpsLocalTest, RetryHappensAtMostOnce) {
    // The kept-alive connection is dropped after "/1"; the retry of "/2" on a new connection is
    // then dropped without an answer too, and that failure is reported.
    const LocalServer server(certificate, [](const Received& request) -> LocalServer::Reply {
        if (request.target == "/1") {
            return LocalServer::Respond{.body = "ok", .drop = true};
        }
        return LocalServer::Drop{};
    });
    const auto results = request_in_turn(server.endpoint(), {{.target = "/1"}, {.target = "/2"}});

    ASSERT_EQ(results.size(), 2u);
    expect_response(results[0]);
    ASSERT_FALSE(results[1]);
    EXPECT_EQ(results[1].error().error, errc::connection_lost) << results[1].error().cause.message();
    EXPECT_EQ(server.received().size(), 2u);
    EXPECT_EQ(server.connections(), 2);
}

TEST_F(HttpsLocalTest, EveryQueuedRequestTriesToConnect) {
    std::string port;
    {
        asio::io_context io;
        const tcp::acceptor acceptor(io, {asio::ip::make_address("127.0.0.1"), 0});
        port = std::to_string(acceptor.local_endpoint().port());
    }
    // One address, not localhost's two: Windows takes ~2s per refused one, and the requests
    // connect in turn, so with both they would not all fail within the deadline.
    const auto results = request_all({.host = "127.0.0.1", .port = port}, {{.target = "/1"}, {.target = "/2"}});

    ASSERT_EQ(results.size(), 2u);
    for (const auto& result: results) {
        ASSERT_FALSE(result);
        EXPECT_EQ(result.error().error, errc::connect_failed);
    }
}

TEST_F(HttpsLocalTest, ReconnectingDoesNotWaitForDelayedAcks) {
    // Each request opens a new connection. With Nagle's algorithm on, the request written right
    // after the TLS handshake waits for the server's delayed ACK, ~40 ms each on Linux.
    const LocalServer server(certificate, [](const Received& request) { return LocalServer::Respond{.body = request.target, .close = true}; });
    constexpr int count = 20;
    const std::vector<HttpsRequest> requests(count, HttpsRequest{.target = "/"});
    const auto start = std::chrono::steady_clock::now();
    const auto results = request_in_turn(server.endpoint(), requests);
    const auto elapsed = std::chrono::steady_clock::now() - start;

    ASSERT_EQ(results.size(), static_cast<std::size_t>(count));
    EXPECT_EQ(server.connections(), count);
    EXPECT_LT(elapsed, count * 25ms);
}

// ---- Client lifecycle ---------------------------------------------------------------------------

TEST_F(HttpsLocalTest, CloseFromAHandlerAbortsTheQueuedRequests) {
    const LocalServer server(certificate, echo_target);
    const auto client = create_or_throw(server.endpoint());
    std::vector<HttpsResult> results;
    for (const char* target: {"/1", "/2", "/3"}) {
        client.request({.target = target}, [&](HttpsResult result, HttpsConnection) {
            results.push_back(std::move(result));
            if (results.size() == 1) {
                client.close();
            }
        });
    }
    run_with_deadline(client);

    ASSERT_EQ(results.size(), 3u);
    EXPECT_EQ(expect_response(results[0]).body, "/1");
    for (std::size_t i = 1; i < results.size(); ++i) {
        ASSERT_FALSE(results[i]);
        EXPECT_EQ(results[i].error().error, errc::aborted);
        EXPECT_EQ(results[i].error().stage, HttpsStage::queued);
    }
    EXPECT_EQ(server.received().size(), 1u);
}

TEST_F(HttpsLocalTest, PollDrivesRequestsWithoutBlocking) {
    const LocalServer server(certificate, echo_target);
    const auto client = create_or_throw(server.endpoint());
    std::optional<HttpsResult> result;
    client.request({.target = "/polled"}, [&](HttpsResult r, HttpsConnection) { result = std::move(r); });

    const auto deadline = std::chrono::steady_clock::now() + 10s;
    while (!result && std::chrono::steady_clock::now() < deadline) {
        static_cast<void>(client.poll());
        std::this_thread::sleep_for(1ms);
    }

    ASSERT_TRUE(result) << "timed out";
    EXPECT_EQ(expect_response(*result).body, "/polled");
    EXPECT_EQ(client.poll(), 0u); // nothing left to do, and it did not block
}

TEST_F(HttpsLocalTest, MovedClientKeepsWorking) {
    const LocalServer server(certificate, echo_target);
    const IOContext context;
    auto original = create_or_throw(context, server.endpoint());
    const HttpsClient client = std::move(original);
    std::optional<HttpsResult> result;
    client.request({.target = "/moved"}, [&](HttpsResult r, HttpsConnection) {
        result = std::move(r);
        context.stop();
    });
    run_with_deadline(context);

    ASSERT_TRUE(result);
    EXPECT_EQ(expect_response(*result).body, "/moved");
}

TEST_F(HttpsLocalTest, DestroyingTheClientWithARequestInFlightIsSafe) {
    const LocalServer server(certificate, [](const Received&) { return LocalServer::Hang{}; });
    bool called = false;
    {
        const auto client = create_or_throw(server.endpoint());
        client.request({.target = "/"}, [&called](HttpsResult, HttpsConnection) { called = true; });
        client.request({.target = "/queued"}, [&called](HttpsResult, HttpsConnection) { called = true; });
        const auto deadline = std::chrono::steady_clock::now() + 10s;
        while (server.received().empty() && std::chrono::steady_clock::now() < deadline) {
            static_cast<void>(client.poll());
            std::this_thread::sleep_for(1ms);
        }
        ASSERT_EQ(server.received().size(), 1u);
    }
    EXPECT_FALSE(called); // handlers only run from run() or poll()
}

TEST_F(HttpsLocalTest, DestroyedClientNeverCallsBackWhileTheContextRuns) {
    const LocalServer server(certificate, [](const Received&) { return LocalServer::Hang{}; });
    const IOContext context;
    bool called = false;
    {
        const auto client = create_or_throw(context, server.endpoint());
        client.request({.target = "/"}, [&called](HttpsResult, HttpsConnection) { called = true; });
        client.request({.target = "/queued"}, [&called](HttpsResult, HttpsConnection) { called = true; });
        const auto deadline = std::chrono::steady_clock::now() + 10s;
        while (server.received().empty() && std::chrono::steady_clock::now() < deadline) {
            static_cast<void>(context.poll());
            std::this_thread::sleep_for(1ms);
        }
        ASSERT_EQ(server.received().size(), 1u);
    }
    // The cancelled exchange's handlers run without the client.
    const scoof::io::Timer stop = context.after(100ms, [&] { context.stop(); });
    run_with_deadline(context);

    EXPECT_FALSE(called);
}

TEST_F(HttpsLocalTest, ClientsOnOneContextWorkAtOnce) {
    const LocalServer first(certificate, echo_target);
    const LocalServer second(certificate, echo_target);
    const IOContext context;
    const auto a = create_or_throw(context, first.endpoint());
    const auto b = create_or_throw(context, second.endpoint());
    std::vector<std::string> bodies;
    const auto record = [&](HttpsResult result, HttpsConnection) {
        bodies.push_back(expect_response(result).body);
        if (bodies.size() == 4) {
            context.stop();
        }
    };
    a.request({.target = "/a1"}, record);
    b.request({.target = "/b1"}, record);
    a.request({.target = "/a2"}, record);
    b.request({.target = "/b2"}, record);
    run_with_deadline(context);

    ASSERT_EQ(bodies.size(), 4u);
    std::ranges::sort(bodies);
    EXPECT_EQ(bodies, (std::vector<std::string>{"/a1", "/a2", "/b1", "/b2"}));
    EXPECT_EQ(first.connections(), 1);
    EXPECT_EQ(second.connections(), 1);
}

TEST_F(HttpsLocalTest, HandlerChainsRequestsThroughItsConnection) {
    // As a paged download does: each page's handler asks for the next.
    const LocalServer server(certificate, echo_target);
    const IOContext context;
    const auto client = create_or_throw(context, server.endpoint());
    std::vector<std::string> pages;
    std::function<void(HttpsResult, HttpsConnection)> on_page = [&](HttpsResult result, const HttpsConnection connection) {
        pages.push_back(expect_response(result).body);
        if (pages.size() < 3) {
            connection.request({.target = "/page" + std::to_string(pages.size())}, on_page);
        } else {
            context.stop();
        }
    };
    client.request({.target = "/page0"}, on_page);
    run_with_deadline(context);

    EXPECT_EQ(pages, (std::vector<std::string>{"/page0", "/page1", "/page2"}));
    EXPECT_EQ(server.connections(), 1);
}

TEST_F(HttpsLocalTest, ConnectionCloseFromAHandlerAbortsTheQueuedRequests) {
    const LocalServer server(certificate, echo_target);
    const IOContext context;
    const auto client = create_or_throw(context, server.endpoint());
    std::vector<HttpsResult> results;
    for (const char* target: {"/1", "/2"}) {
        client.request({.target = target}, [&](HttpsResult result, const HttpsConnection connection) {
            results.push_back(std::move(result));
            if (results.size() == 1) {
                connection.close(); // calls the other handler before returning
                context.stop();
            }
        });
    }
    run_with_deadline(context);

    ASSERT_EQ(results.size(), 2u);
    EXPECT_EQ(expect_response(results[0]).body, "/1");
    ASSERT_FALSE(results[1]);
    EXPECT_EQ(results[1].error().error, errc::aborted);
}

TEST_F(HttpsLocalTest, ClientMayBeDestroyedFromItsOwnHandler) {
    const LocalServer server(certificate, echo_target);
    const IOContext context;
    std::optional<HttpsClient> client = create_or_throw(context, server.endpoint());
    int called = 0;
    client->request({.target = "/1"}, [&](HttpsResult, HttpsConnection) {
        ++called;
        client.reset(); // drops the queued request below without calling it
    });
    client->request({.target = "/2"}, [&](HttpsResult, HttpsConnection) { ++called; });
    const scoof::io::Timer stop = context.after(200ms, [&] { context.stop(); });
    run_with_deadline(context);

    EXPECT_EQ(called, 1);
    EXPECT_FALSE(client);
}

TEST(HttpsNames, NameMethodsAndStages) {
    using scoof::https::HttpMethod;
    EXPECT_EQ(to_string(HttpMethod::get), "GET");
    EXPECT_EQ(to_string(HttpMethod::delete_), "DELETE");
    EXPECT_EQ(to_string(HttpsStage::queued), "queued");
    EXPECT_EQ(to_string(HttpsStage::tls_handshake), "TLS handshake");
}

// Without TLS, against a plain HTTP server, as of a QuestDB beside the program.
TEST_F(HttpsLocalTest, PlainHttpRequestsGoOverOneConnection) {
    const scoof::test::HttpTestServer server([](const scoof::test::HttpReceived& request) {
        return scoof::test::HttpTestServer::Respond{.body = request.target};
    });
    const auto results = request_all({.host = "localhost", .port = server.port()}, {{.target = "/1"}, {.target = "/2"}}, {.tls = false});

    ASSERT_EQ(results.size(), 2u);
    EXPECT_EQ(expect_response(results[0]).body, "/1");
    EXPECT_EQ(expect_response(results[1]).body, "/2");
    EXPECT_EQ(server.connections(), 1);
    const auto received = server.received();
    ASSERT_EQ(received.size(), 2u);
    EXPECT_EQ(received[0].header("Host"), "localhost:" + server.port());
}

TEST_F(HttpsLocalTest, PlainHttpOpensANewConnectionOnceTheServerDropsTheIdleOne) {
    const scoof::test::HttpTestServer server([](const scoof::test::HttpReceived& request) {
        return scoof::test::HttpTestServer::Respond{.body = request.target, .drop = request.target == "/1"};
    });
    const auto results = request_in_turn({.host = "localhost", .port = server.port()}, {{.target = "/1"}, {.method = HttpMethod::post, .target = "/2"}},
                                         {.tls = false}, 100ms);

    ASSERT_EQ(results.size(), 2u);
    EXPECT_EQ(expect_response(results[0]).body, "/1");
    EXPECT_EQ(expect_response(results[1]).body, "/2");
    EXPECT_EQ(server.connections(), 2);
}

TEST_F(HttpsLocalTest, PlainHttpSetsUpNoTls) {
    // A CA file that does not exist fails the creation of a client of TLS, but not of one without.
    const ScopedEnv missing("SSL_CERT_FILE", (std::filesystem::temp_directory_path() / "no_such_ca_file.pem").string());
    const IOContext context;
    EXPECT_FALSE(HttpsClient::create(context, {.host = "localhost"}));
    EXPECT_TRUE(HttpsClient::create(context, {.host = "localhost", .port = "80"}, {.tls = false}));
}
