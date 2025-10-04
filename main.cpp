#include <boost/beast/core.hpp>
#include <boost/beast/http.hpp>
#include <boost/beast/ssl.hpp>
#include <boost/asio/as_tuple.hpp>
#include <boost/asio/awaitable.hpp>
#include <boost/asio/co_spawn.hpp>

#include <cstdlib>
#include <iostream>
#include <string>

#include "net/Session.h"

namespace beast = boost::beast;         // from <boost/beast.hpp>
namespace http = beast::http;           // from <boost/beast/http.hpp>
namespace net = boost::asio;            // from <boost/asio.hpp>
namespace ssl = boost::asio::ssl;       // from <boost/asio/ssl.hpp>
using tcp = boost::asio::ip::tcp;       // from <boost/asio/ip/tcp.hpp>

//------------------------------------------------------------------------------
static net::awaitable<void> exec() {
    auto session = co_await core::Session::create("api.binance.com", "443");
    co_await session.get("/api/v3/ticker/price?symbol=BTCUSDT");
    const auto res = co_await session.request();
    std::cout << res << std::endl;
}

static void exception_handler(const std::exception_ptr& e) {
    if (!e) return;
    try {
        std::rethrow_exception(e);
    } catch (std::exception &ex) {
        std::cerr << "Error: " << ex.what() << "\n";
    }
}

int main(int argc, char** argv) {
    // The io_context is required for all I/O
    net::io_context ioc;

    net::co_spawn(ioc, exec(), exception_handler);
    ioc.run();
    return EXIT_SUCCESS;
}