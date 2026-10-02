// Tests for HttpsClient against a local TLS HTTP server, so they need no internet access.
// The server's certificate is made at startup and trusted through SSL_CERT_FILE, which the
// client honours.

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
#include <boost/beast/core.hpp>
#include <boost/beast/http.hpp>
#include <boost/beast/ssl.hpp>

#include "https/HttpsClient.h"
#include "tls_test_utils.h"

namespace {
    namespace asio = boost::asio;
    namespace beast = boost::beast;
    namespace http = beast::http;
    namespace ssl = asio::ssl;
    using tcp = asio::ip::tcp;
    using boost::system::error_code;

    using scoof::https::HttpMethod;
    using scoof::https::HttpsClient;
    using scoof::https::HttpsEndpoint;
    using scoof::https::HttpsHeader;
    using scoof::https::HttpsOptions;
    using scoof::https::HttpsRequest;
    using scoof::https::HttpsResponse;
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
        };
        // Closes the connection without answering.
        struct Drop final {};
        // Never answers.
        struct Hang final {};
        using Reply = std::variant<Respond, Drop, Hang>;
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

    // Responds 200 with the request's target as the body.
    LocalServer::Reply echo_target(const Received& request) {
        return LocalServer::Respond{.body = request.target};
    }

    // Runs the loop, stopping it if it has not returned within `deadline`.
    void run_with_deadline(const HttpsClient& client, const std::chrono::milliseconds deadline = 10s) {
        std::jthread watchdog([&client, deadline](const std::stop_token& stop) {
            std::mutex mutex;
            std::condition_variable_any cv;
            std::unique_lock lock(mutex);
            if (!cv.wait_for(lock, stop, deadline, [&stop] { return stop.stop_requested(); })) {
                client.stop();
            }
        });
        client.run();
    }

    HttpsClient create_or_throw(HttpsEndpoint endpoint, HttpsOptions options = {}) {
        auto client = HttpsClient::create(std::move(endpoint), std::move(options));
        if (!client) {
            throw std::system_error(client.error());
        }
        return std::move(*client);
    }

    // Makes all `requests` at once, runs until every one has completed, then closes.
    std::vector<HttpsResult> request_all(HttpsEndpoint endpoint, std::vector<HttpsRequest> requests, HttpsOptions options = {}) {
        const auto client = create_or_throw(std::move(endpoint), std::move(options));
        std::vector<HttpsResult> results;
        const auto count = requests.size();
        for (auto& request: requests) {
            client.request(std::move(request), [&results, &client, count](HttpsResult result) {
                results.push_back(std::move(result));
                if (results.size() == count) {
                    client.close();
                }
            });
        }
        run_with_deadline(client);
        return results;
    }

    // Makes the requests one after another, each from the handler of the one before.
    std::vector<HttpsResult> request_in_turn(HttpsEndpoint endpoint, std::vector<HttpsRequest> requests, HttpsOptions options = {}) {
        const auto client = create_or_throw(std::move(endpoint), std::move(options));
        std::vector<HttpsResult> results;
        std::function<void()> next = [&] {
            if (results.size() == requests.size()) {
                return client.close();
            }
            client.request(requests[results.size()], [&](HttpsResult result) {
                results.push_back(std::move(result));
                next();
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

TEST_F(HttpsLocalTest, IdempotentRequestIsRetriedWhenTheKeptAliveConnectionWasDropped) {
    const LocalServer server(certificate, [](const Received& request) { return LocalServer::Respond{.body = request.target, .drop = true}; });
    const auto results = request_in_turn(server.endpoint(), {{.target = "/1"}, {.method = HttpMethod::delete_, .target = "/2"}});

    ASSERT_EQ(results.size(), 2u);
    EXPECT_EQ(expect_response(results[0]).body, "/1");
    EXPECT_EQ(expect_response(results[1]).body, "/2");
    EXPECT_EQ(server.connections(), 2);
    EXPECT_EQ(server.received().size(), 2u);
}

TEST_F(HttpsLocalTest, PostIsNotRetriedWhenTheKeptAliveConnectionWasDropped) {
    const LocalServer server(certificate, [](const Received& request) { return LocalServer::Respond{.body = request.target, .drop = true}; });
    const auto results = request_in_turn(server.endpoint(), {{.target = "/1"}, {.method = HttpMethod::post, .target = "/order"}});

    ASSERT_EQ(results.size(), 2u);
    expect_response(results[0]);
    ASSERT_FALSE(results[1]);
    EXPECT_EQ(results[1].error().error, errc::connection_lost) << results[1].error().cause.message();
    EXPECT_TRUE(results[1].error().stage == HttpsStage::write || results[1].error().stage == HttpsStage::read);
    EXPECT_EQ(server.received().size(), 1u);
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
        client.request({.target = target}, [&results](HttpsResult result) { results.push_back(std::move(result)); });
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
    client.request({.target = "/"}, [&](HttpsResult) {
        client.close();
        client.request({.target = "/late"}, [&](HttpsResult result) { after_close = std::move(result); });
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
            client.request({.target = "/" + std::to_string(i)}, [&client, &bodies](HttpsResult result) {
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
    const auto client = HttpsClient::create({.host = "localhost"});

    ASSERT_FALSE(client);
    EXPECT_EQ(client.error(), errc::ca_file_not_found) << client.error().message();
}
