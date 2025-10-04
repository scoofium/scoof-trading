#define BOOST_TEST_MODULE server_connector

#include <boost/test/included/unit_test.hpp>
#include <boost/json.hpp>
#include <boost/asio/co_spawn.hpp>

#include <net/Session.h>

namespace net = boost::asio;            // from <boost/asio.hpp>
namespace ssl = boost::asio::ssl;       // from <boost/asio/ssl.hpp>
using tcp = boost::asio::ip::tcp;       // from <boost/asio/ip/tcp.hpp>

static net::awaitable<boost::json::object> request() {
    auto session = co_await core::Session::create("api.binance.com", "443");
    co_await session.get("/api/v3/ticker/price?symbol=BTCUSDT");
    const auto res = co_await session.request();
    co_return boost::json::parse(res.body()).as_object();
}

static void exception_handler(const std::exception_ptr &e, const boost::json::object &json) {
    if (!e) {
        BOOST_ASSERT(json.contains("price"));
        return;
    }
    try {
        std::rethrow_exception(e);
    } catch (std::exception &ex) {
        std::cerr << "Error: " << ex.what() << "\n";
    }
}

BOOST_AUTO_TEST_SUITE(connect_binance)

BOOST_AUTO_TEST_CASE(get_price) {
    // The io_context is required for all I/O
    boost::asio::io_context ioc;

    net::co_spawn(ioc, request(), exception_handler);
    ioc.run();
}

BOOST_AUTO_TEST_SUITE_END()