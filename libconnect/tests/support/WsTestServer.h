#pragma once

#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include <boost/asio/ip/tcp.hpp>
#include <boost/asio/post.hpp>
#include <boost/asio/ssl.hpp>
#include <boost/beast/core.hpp>
#include <boost/beast/ssl.hpp>
#include <boost/beast/websocket.hpp>

#include "tls_test_utils.h"

namespace scoof::test {
    // A TLS WebSocket server on the loopback addresses, on its own thread, for tests of clients
    // that reconnect: it accepts every connection, records the text frames each one sends, and
    // sends to or drops the latest one on request. Pings are answered, as Beast does.
    //
    // Every member may be called from any thread.
    class WsTestServer final {
    public:
        struct Frame final {
            std::size_t connection; // 0 for the first accepted, and so on
            std::string text;
        };

        explicit WsTestServer(const Certificate& certificate):
            _tls(boost::asio::ssl::context::tls_server) {
            _tls.use_certificate_chain(boost::asio::buffer(certificate.cert_pem));
            _tls.use_private_key(boost::asio::buffer(certificate.key_pem), boost::asio::ssl::context::pem);
            auto loopback = listen_on_loopback(_io);
            _acceptors = std::move(loopback.acceptors);
            _port = loopback.port;
            for (auto& acceptor: _acceptors) {
                accept(acceptor);
            }
            _thread = std::jthread([this] { _io.run(); });
        }

        ~WsTestServer() {
            _io.stop();
        }

        WsTestServer(const WsTestServer&) = delete;
        WsTestServer& operator=(const WsTestServer&) = delete;

        [[nodiscard]]
        std::string port() const {
            return std::to_string(_port);
        }

        // Connections whose WebSocket handshake completed.
        [[nodiscard]]
        std::size_t connections() const {
            const std::lock_guard lock(_mutex);
            return _accepted;
        }

        [[nodiscard]]
        std::vector<Frame> received() const {
            const std::lock_guard lock(_mutex);
            return _received;
        }

        // The texts the connection `index` sent.
        [[nodiscard]]
        std::vector<std::string> received_on(const std::size_t index) const {
            const std::lock_guard lock(_mutex);
            std::vector<std::string> texts;
            for (const auto& frame: _received) {
                if (frame.connection == index) {
                    texts.push_back(frame.text);
                }
            }
            return texts;
        }

        // Sends `text` on the latest connection.
        void send(std::string text) {
            boost::asio::post(_io, [this, text = std::move(text)]() mutable {
                if (const auto connection = latest()) {
                    connection->outbox.push_back(std::move(text));
                    if (connection->outbox.size() == 1) {
                        write(connection);
                    }
                }
            });
        }

        // Closes the latest connection's TCP without a close frame, as a broken link would.
        void drop() {
            boost::asio::post(_io, [this] {
                if (const auto connection = latest()) {
                    boost::system::error_code ignored;
                    boost::beast::get_lowest_layer(connection->ws).socket().close(ignored);
                }
            });
        }

    private:
        using tcp = boost::asio::ip::tcp;
        using error_code = boost::system::error_code;
        using Stream = boost::beast::websocket::stream<boost::beast::ssl_stream<boost::beast::tcp_stream>>;

        struct Connection final {
            Connection(tcp::socket socket, boost::asio::ssl::context& tls, const std::size_t index):
                ws(std::move(socket), tls),
                index(index) {}

            Stream ws;
            std::size_t index;
            boost::beast::flat_buffer buffer;
            std::deque<std::string> outbox;
        };

        void accept(tcp::acceptor& acceptor) {
            acceptor.async_accept([this, &acceptor](const error_code ec, tcp::socket socket) {
                if (ec) {
                    return;
                }
                auto connection = std::make_shared<Connection>(std::move(socket), _tls, _connections.size());
                _connections.push_back(connection);
                connection->ws.next_layer().async_handshake(boost::asio::ssl::stream_base::server, [this, connection](const error_code tls_ec) {
                    if (tls_ec) {
                        return;
                    }
                    connection->ws.async_accept([this, connection](const error_code ws_ec) {
                        if (ws_ec) {
                            return;
                        }
                        {
                            const std::lock_guard lock(_mutex);
                            ++_accepted;
                        }
                        read(connection);
                    });
                });
                accept(acceptor);
            });
        }

        void read(const std::shared_ptr<Connection>& connection) {
            connection->ws.async_read(connection->buffer, [this, connection](const error_code ec, std::size_t) {
                if (ec) {
                    return;
                }
                {
                    const std::lock_guard lock(_mutex);
                    _received.push_back({connection->index, boost::beast::buffers_to_string(connection->buffer.data())});
                }
                connection->buffer.clear();
                read(connection);
            });
        }

        void write(const std::shared_ptr<Connection>& connection) {
            connection->ws.text(true);
            connection->ws.async_write(boost::asio::buffer(connection->outbox.front()), [this, connection](const error_code ec, std::size_t) {
                if (ec) {
                    return;
                }
                connection->outbox.pop_front();
                if (!connection->outbox.empty()) {
                    write(connection);
                }
            });
        }

        [[nodiscard]]
        std::shared_ptr<Connection> latest() const {
            return _connections.empty() ? nullptr : _connections.back();
        }

        boost::asio::io_context _io;
        boost::asio::ssl::context _tls;
        std::vector<tcp::acceptor> _acceptors;
        boost::asio::ip::port_type _port{};
        std::vector<std::shared_ptr<Connection>> _connections; // the server thread's only

        mutable std::mutex _mutex;
        std::size_t _accepted{0};
        std::vector<Frame> _received;

        std::jthread _thread; // last, so it is joined before the rest is destroyed
    };
}
