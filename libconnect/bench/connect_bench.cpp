// Latency and throughput of WSClient and HttpsClient against local TLS servers on loopback.
//
// Loopback takes the network out of the picture, so what is left is the client's own cost:
// TLS, framing, the event loop and copies. The client runs in a busy-poll loop, as a
// trading engine would.

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <print>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include <boost/asio/ip/tcp.hpp>
#include <boost/asio/ssl.hpp>
#include <boost/beast/core.hpp>
#include <boost/beast/http.hpp>
#include <boost/beast/ssl.hpp>
#include <boost/beast/websocket.hpp>

#include "connect/https/HttpsClient.h"
#include "connect/io/IOContext.h"
#include "connect/ws/WSClient.h"
#include "tls_test_utils.h"

namespace {
    namespace asio = boost::asio;
    namespace beast = boost::beast;
    namespace http = beast::http;
    namespace websocket = beast::websocket;
    namespace ssl = asio::ssl;
    using tcp = asio::ip::tcp;
    using Clock = std::chrono::steady_clock;

    ssl::context server_tls(const scoof::test::Certificate& certificate) {
        ssl::context tls(ssl::context::tls_server);
        tls.use_certificate_chain(asio::buffer(certificate.cert_pem));
        tls.use_private_key(asio::buffer(certificate.key_pem), ssl::context::pem);
        return tls;
    }

    // Echoes every WebSocket message back, for each client in turn, on its own thread.
    class EchoServer final {
    public:
        explicit EchoServer(const scoof::test::Certificate& certificate):
            _tls(server_tls(certificate)),
            _acceptor(_io, {asio::ip::address_v4::loopback(), 0}) {
            _thread = std::jthread([this] { serve(); });
        }

        [[nodiscard]]
        std::string port() const {
            return std::to_string(_acceptor.local_endpoint().port());
        }

    private:
        void serve() {
            for (;;) {
                beast::error_code ec;
                websocket::stream<ssl::stream<tcp::socket>> ws(_acceptor.accept(), _tls);
                ws.next_layer().next_layer().set_option(tcp::no_delay(true));
                ws.next_layer().handshake(ssl::stream_base::server, ec);
                if (!ec) {
                    ws.accept(ec);
                }
                beast::flat_buffer buffer;
                while (!ec) {
                    ws.read(buffer, ec);
                    if (!ec) {
                        ws.text(ws.got_text());
                        ws.write(buffer.cdata(), ec);
                        buffer.clear();
                    }
                }
            }
        }

        asio::io_context _io;
        ssl::context _tls;
        tcp::acceptor _acceptor;
        std::jthread _thread;
    };

    // Answers every request with a small JSON body and headers like an exchange's.
    class HttpServer final {
    public:
        explicit HttpServer(const scoof::test::Certificate& certificate):
            _tls(server_tls(certificate)),
            _acceptor(_io, {asio::ip::address_v4::loopback(), 0}) {
            _thread = std::jthread([this] { serve(); });
        }

        [[nodiscard]]
        std::string port() const {
            return std::to_string(_acceptor.local_endpoint().port());
        }

    private:
        void serve() {
            for (;;) {
                beast::error_code ec;
                ssl::stream<tcp::socket> stream(_acceptor.accept(), _tls);
                stream.next_layer().set_option(tcp::no_delay(true));
                stream.handshake(ssl::stream_base::server, ec);
                beast::flat_buffer buffer;
                while (!ec) {
                    http::request<http::string_body> request;
                    http::read(stream, buffer, request, ec);
                    if (ec) {
                        break;
                    }
                    http::response<http::string_body> response(http::status::ok, 11);
                    response.set(http::field::content_type, "application/json;charset=UTF-8");
                    response.set(http::field::server, "nginx");
                    response.set(http::field::date, "Sat, 03 Oct 2026 12:00:00 GMT");
                    response.set("x-mbx-uuid", "0f4c2a9e-5b8d-4e6f-9a1b-2c3d4e5f6a7b");
                    response.set("x-mbx-used-weight", "1");
                    response.set("x-mbx-used-weight-1m", "1");
                    response.set(http::field::strict_transport_security, "max-age=31536000; includeSubdomains");
                    response.set("x-frame-options", "SAMEORIGIN");
                    response.set("x-xss-protection", "1; mode=block");
                    response.set("x-content-type-options", "nosniff");
                    response.set(http::field::cache_control, "no-cache, no-store, must-revalidate");
                    response.body() = R"({"symbol":"BTCUSDT","price":"123456.78000000"})";
                    response.keep_alive(request.keep_alive());
                    response.prepare_payload();
                    http::write(stream, response, ec);
                }
            }
        }

        asio::io_context _io;
        ssl::context _tls;
        tcp::acceptor _acceptor;
        std::jthread _thread;
    };

    void report(const std::string_view name, std::vector<Clock::duration>& samples) {
        std::ranges::sort(samples);
        const auto us = [&](const double q) {
            const auto index = static_cast<std::size_t>(q * static_cast<double>(samples.size() - 1));
            return std::chrono::duration<double, std::micro>(samples[index]).count();
        };
        std::println("{:<28} n={:<7} p50={:8.2f}us  p90={:8.2f}us  p99={:8.2f}us  max={:8.2f}us",
                     name, samples.size(), us(0.5), us(0.9), us(0.99), us(1.0));
        std::fflush(stdout);
    }

    void ws_round_trip(const EchoServer& server, const std::string& ca, const std::size_t size, const int count) {
        const std::string message(size, 'x');
        std::vector<Clock::duration> samples;
        samples.reserve(static_cast<std::size_t>(count));
        Clock::time_point sent;
        bool done = false;

        const scoof::io::IOContext context;
        auto client = scoof::ws::WSClient::connect(
            context,
            {.host = "localhost", .port = server.port()},
            {
                .on_open = [&](const scoof::ws::WSConnection ws) { sent = Clock::now(); ws.send(message); },
                .on_message = [&](const scoof::ws::WSConnection ws, std::string_view) {
                    samples.push_back(Clock::now() - sent);
                    if (std::ssize(samples) == count) {
                        ws.close();
                    } else {
                        sent = Clock::now();
                        ws.send(message);
                    }
                },
                .on_close = [&](const scoof::ws::WSCloseInfo&) { done = true; },
            },
            {.ca_certificates = ca});
        while (!done) {
            (void)context.poll();
        }
        report(std::format("ws round trip {}B", size), samples);
    }

    void ws_burst(const EchoServer& server, const std::string& ca, const std::size_t size, const int count) {
        const std::string message(size, 'x');
        Clock::time_point start;
        Clock::duration elapsed{};
        int received = 0;
        bool done = false;

        const scoof::io::IOContext context;
        auto client = scoof::ws::WSClient::connect(
            context,
            {.host = "localhost", .port = server.port()},
            {
                .on_open = [&](const scoof::ws::WSConnection ws) {
                    start = Clock::now();
                    for (int i = 0; i < count; ++i) {
                        ws.send(message);
                    }
                },
                .on_message = [&](const scoof::ws::WSConnection ws, std::string_view) {
                    if (++received == count) {
                        elapsed = Clock::now() - start;
                        ws.close();
                    }
                },
                .on_close = [&](const scoof::ws::WSCloseInfo&) { done = true; },
            },
            {.ca_certificates = ca});
        while (!done) {
            (void)context.poll();
        }
        const double seconds = std::chrono::duration<double>(elapsed).count();
        std::println("{:<28} n={:<7} {:8.0f} msg/s  total={:.1f}ms", std::format("ws burst echo {}B", size), count,
                     count / seconds, seconds * 1e3);
        std::fflush(stdout);
    }

    void https_round_trip(const HttpServer& server, const std::string& ca, const int count) {
        const scoof::io::IOContext context;
        auto client = scoof::https::HttpsClient::create(context, {.host = "localhost", .port = server.port()}, {.ca_certificates = ca});
        std::vector<Clock::duration> samples;
        samples.reserve(static_cast<std::size_t>(count));
        for (int i = 0; i < count; ++i) {
            bool done = false;
            const auto sent = Clock::now();
            client->request({.target = "/api/v3/ticker/price?symbol=BTCUSDT", .headers = {{"X-MBX-APIKEY", "key"}}},
                            [&](const scoof::https::HttpsResult&, scoof::https::HttpsConnection) { done = true; });
            while (!done) {
                (void)context.poll();
            }
            if (i > 0) { // the first one connects
                samples.push_back(Clock::now() - sent);
            }
        }
        report("https request (kept alive)", samples);
    }

    void https_connect(const HttpServer& server, const std::string& ca, const int count) {
        const scoof::io::IOContext context;
        auto client = scoof::https::HttpsClient::create(context, {.host = "localhost", .port = server.port()}, {.ca_certificates = ca});
        std::vector<Clock::duration> samples;
        for (int i = 0; i < count; ++i) {
            bool done = false;
            const auto sent = Clock::now();
            // "Connection: close" makes the client reconnect for the next request.
            client->request({.target = "/", .headers = {{"Connection", "close"}}},
                            [&](const scoof::https::HttpsResult&, scoof::https::HttpsConnection) { done = true; });
            while (!done) {
                (void)context.poll();
            }
            samples.push_back(Clock::now() - sent);
        }
        report("https request (new conn)", samples);
    }
}

// Usage: connect_bench [name-substring], e.g. "burst" runs only the burst benchmark.
int main(const int argc, char** argv) {
    const std::string_view filter = argc > 1 ? argv[1] : "";
    const auto selected = [filter](const std::string_view name) { return name.contains(filter); };

    const auto certificate = scoof::test::make_localhost_certificate();
    const EchoServer echo(certificate);
    const HttpServer http(certificate);
    const auto& ca = certificate.cert_pem;

    if (selected("ws round trip")) {
        ws_round_trip(echo, ca, 64, 50'000);
        ws_round_trip(echo, ca, 1024, 50'000);
        ws_round_trip(echo, ca, 16 * 1024, 10'000);
    }
    if (selected("ws burst")) {
        ws_burst(echo, ca, 100, 200'000);
    }
    if (selected("https kept alive")) {
        https_round_trip(http, ca, 20'000);
    }
    if (selected("https new conn")) {
        https_connect(http, ca, 500);
    }

    // The servers' threads block in accept() for good, so skip joining them.
    std::fflush(stdout);
    std::_Exit(0);
}
