#pragma once

// A plain HTTP server on the loopback addresses, on a thread of its own, that answers each
// request as its script says: what tests of a client of plain HTTP talk to, such as the HTTPS
// client without TLS, and the ILP client in QuestDB's place.

#include <atomic>
#include <cstddef>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <variant>
#include <vector>

#include <boost/asio/io_context.hpp>
#include <boost/asio/ip/tcp.hpp>
#include <boost/beast/core.hpp>
#include <boost/beast/http.hpp>

#include "tls_test_utils.h"

namespace scoof::test {
    // A request as the server received it.
    struct HttpReceived final {
        std::string method;
        std::string target;
        std::string body;
        std::vector<std::pair<std::string, std::string>> headers;

        // The first header of `name`, ignoring case, or "".
        [[nodiscard]]
        std::string header(const std::string_view name) const {
            for (const auto& [key, value]: headers) {
                if (boost::beast::iequals(key, name)) {
                    return value;
                }
            }
            return {};
        }
    };

    class HttpTestServer final {
    public:
        // Answers, keeping the connection open unless `close` (sent as Connection: close) or
        // `drop` (closed after the answer without saying so).
        struct Respond final {
            unsigned status = 200;
            std::string body{};
            std::vector<std::pair<std::string, std::string>> headers{};
            bool close = false;
            bool drop = false;
        };
        // Closes the connection without answering.
        struct Drop final {};
        // Never answers.
        struct Hang final {};
        using Reply = std::variant<Respond, Drop, Hang>;
        using Script = std::function<Reply(const HttpReceived&)>;

        explicit HttpTestServer(Script script):
            _script(std::move(script)) {
            auto loopback = listen_on_loopback(_io);
            _acceptors = std::move(loopback.acceptors);
            _port = loopback.port;
            for (auto& acceptor: _acceptors) {
                accept(acceptor);
            }
            _thread = std::jthread([this] { _io.run(); });
        }

        ~HttpTestServer() {
            _io.stop();
        }

        HttpTestServer(const HttpTestServer&) = delete;
        HttpTestServer& operator=(const HttpTestServer&) = delete;

        [[nodiscard]]
        std::string port() const {
            return std::to_string(_port);
        }

        [[nodiscard]]
        int connections() const {
            return _connections.load();
        }

        [[nodiscard]]
        std::vector<HttpReceived> received() const {
            const std::scoped_lock lock(_mutex);
            return _received;
        }

    private:
        using tcp = boost::asio::ip::tcp;
        using error_code = boost::system::error_code;

        struct Connection final {
            explicit Connection(tcp::socket socket):
                stream(std::move(socket)) {}

            boost::beast::tcp_stream stream;
            boost::beast::flat_buffer buffer;
            boost::beast::http::request<boost::beast::http::string_body> request;
            boost::beast::http::response<boost::beast::http::string_body> response;
        };
        using ConnectionPtr = std::shared_ptr<Connection>;

        void accept(tcp::acceptor& acceptor) {
            acceptor.async_accept([this, &acceptor](const error_code ec, tcp::socket socket) {
                if (ec) {
                    return;
                }
                ++_connections;
                auto connection = std::make_shared<Connection>(std::move(socket));
                _open.push_back(connection); // kept, so a hanging connection stays open
                read(connection);
                accept(acceptor);
            });
        }

        void read(const ConnectionPtr& connection) {
            connection->request = {};
            boost::beast::http::async_read(connection->stream, connection->buffer, connection->request,
                                           [this, connection](const error_code ec, std::size_t) {
                                               if (!ec) {
                                                   answer(connection);
                                               }
                                           });
        }

        void answer(const ConnectionPtr& connection) {
            const auto& request = connection->request;
            HttpReceived received{
                .method = std::string(request.method_string()),
                .target = std::string(request.target()),
                .body = request.body(),
                .headers = {},
            };
            for (const auto& field: request) {
                received.headers.emplace_back(std::string(field.name_string()), std::string(field.value()));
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
            response = {static_cast<boost::beast::http::status>(respond->status), request.version()};
            for (const auto& [name, value]: respond->headers) {
                response.insert(name, value);
            }
            response.body() = respond->body;
            response.keep_alive(!respond->close);
            response.prepare_payload();

            const bool drop_after = respond->close || respond->drop;
            boost::beast::http::async_write(connection->stream, response, [this, connection, drop_after](const error_code ec, std::size_t) {
                if (ec || drop_after) {
                    return drop(connection);
                }
                read(connection);
            });
        }

        static void drop(const ConnectionPtr& connection) {
            error_code ignored;
            static_cast<void>(connection->stream.socket().close(ignored)); // the error is in `ignored`
        }

        Script _script;
        boost::asio::io_context _io;
        std::vector<tcp::acceptor> _acceptors;
        boost::asio::ip::port_type _port{};
        std::vector<ConnectionPtr> _open;
        std::atomic<int> _connections{0};
        mutable std::mutex _mutex;
        std::vector<HttpReceived> _received;
        std::jthread _thread; // last, so it is joined before the rest is destroyed
    };
}
