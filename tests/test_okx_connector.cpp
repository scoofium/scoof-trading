#define BOOST_TEST_MODULE okx_connector

#include <boost/test/included/unit_test.hpp>
#include <boost/json.hpp>
#include <boost/asio/co_spawn.hpp>
#include "connector/okx/OkxConnector.h"
#include "utils/Utils.h"

namespace net = boost::asio;
namespace ssl = boost::asio::ssl;
using tcp = boost::asio::ip::tcp;


static net::awaitable<void> create_and_cancel_order() {
    const auto credential_file = std::getenv("OKX_CREDENTIALS");
    std::ifstream file(credential_file);
    if (!file.is_open()) {
        const auto filename = credential_file == nullptr ? "NULL" : credential_file;
        throw std::runtime_error(std::format("Cannot open: {}", filename));
    }
    const auto credentials = core::Credentials::load(file);
    if (!credentials.has_value()) {
        throw std::runtime_error(std::format("Cannot parse credentials: {}", credentials.error().what()));
    }

    auto connector = co_await core::okx::OkxConnector::create_connection(core::algo::TradingMode::DEMO, credentials.value());

    const auto order = co_await connector.place_order(core::algo::Instrument::BTC_EUR, core::algo::OrderType::BUY, 1, 100);
    BOOST_TEST(order.has_value());
}

BOOST_AUTO_TEST_SUITE(connect_okx)

BOOST_AUTO_TEST_CASE( order ) {
    // The io_context is required for all I/O
    boost::asio::io_context ioc;

    net::co_spawn(ioc, create_and_cancel_order, utils::exception_handler);
    ioc.run();
}

BOOST_AUTO_TEST_SUITE_END();