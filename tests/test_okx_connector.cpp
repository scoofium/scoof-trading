#define BOOST_TEST_MODULE okx_connector

#include <boost/test/included/unit_test.hpp>
#include <boost/json.hpp>
#include <boost/asio/co_spawn.hpp>
#include "connector/okx/OkxConnector.h"
#include "utils/Timestamp.h"
#include "utils/Utils.h"

namespace net = boost::asio;
namespace ssl = boost::asio::ssl;
using tcp = boost::asio::ip::tcp;


static net::awaitable<void> create_and_cancel_order(boost::asio::io_context& ioc) {
    const auto credentials = utils::load_credentials("OKX_CREDENTIALS");
    auto connector = co_await core::okx::OkxConnector::create_connection(core::algo::TradingMode::DEMO, credentials, ioc);

    const auto order = co_await connector.place_order(core::algo::Instrument::BTC_EUR, core::algo::OrderType::BUY, 1, 100);
    BOOST_TEST(order.has_value());

    const auto order_details = co_await connector.order_details(core::algo::Instrument::BTC_EUR, order.value().ordId);
    BOOST_TEST(order_details.has_value());
    BOOST_TEST(order_details.value() == core::algo::OrderState::Live);

    const auto canceled_order = co_await connector.cancel_order(core::algo::Instrument::BTC_EUR, order.value().ordId);
    BOOST_TEST(canceled_order.has_value());
    BOOST_TEST(canceled_order.value() == order.value().ordId);

    const auto order_details1 = co_await connector.order_details(core::algo::Instrument::BTC_EUR, order.value().ordId);
    BOOST_TEST(order_details1.has_value());
    BOOST_TEST(order_details1.value() == core::algo::OrderState::Canceled);
}

static net::awaitable<void> get_history_sec1(boost::asio::io_context& ioc) {
    const auto credentials = utils::load_credentials("OKX_CREDENTIALS");
    auto connector = co_await core::okx::OkxConnector::create_connection(core::algo::TradingMode::DEMO, credentials, ioc);
    const auto now = core::timestamp::timestamp_ms();
    constexpr core::algo::TimeBar bar(1, core::algo::TimeResolution::SEC);
    const auto history = co_await connector.history_candles(core::algo::Instrument::BTC_EUR, bar, now, std::chrono::seconds(10));
    BOOST_TEST(history.has_value());
    BOOST_TEST(history.value().size() == 10UL);
}

static net::awaitable<void> get_history_sec2(boost::asio::io_context& ioc) {
    const auto credentials = utils::load_credentials("OKX_CREDENTIALS");
    auto connector = co_await core::okx::OkxConnector::create_connection(core::algo::TradingMode::DEMO, credentials, ioc);
    const auto now = core::timestamp::timestamp_ms();
    constexpr core::algo::TimeBar bar(1, core::algo::TimeResolution::SEC);
    const auto history = co_await connector.history_candles(core::algo::Instrument::BTC_EUR, bar, now, std::chrono::seconds(1000));
    BOOST_TEST(history.has_value());
    BOOST_TEST(history.value().size() == 1000UL);
}

static net::awaitable<void> get_history_min1(boost::asio::io_context& ioc) {
    const auto credentials = utils::load_credentials("OKX_CREDENTIALS");
    auto connector = co_await core::okx::OkxConnector::create_connection(core::algo::TradingMode::DEMO, credentials, ioc);
    const auto now = core::timestamp::timestamp_ms();
    constexpr core::algo::TimeBar bar(1, core::algo::TimeResolution::MIN);
    const auto history = co_await connector.history_candles(core::algo::Instrument::BTC_EUR, bar, now, std::chrono::minutes(10));
    BOOST_TEST(history.has_value());
    BOOST_TEST(history.value().size() == 10UL);
}

static net::awaitable<void> get_history_min2(boost::asio::io_context& ioc) {
    const auto credentials = utils::load_credentials("OKX_CREDENTIALS");
    auto connector = co_await core::okx::OkxConnector::create_connection(core::algo::TradingMode::DEMO, credentials, ioc);
    const auto now = core::timestamp::timestamp_ms();
    constexpr core::algo::TimeBar bar(1, core::algo::TimeResolution::MIN);
    const auto history = co_await connector.history_candles(core::algo::Instrument::BTC_EUR, bar, now, std::chrono::minutes(3000));
    BOOST_TEST(history.has_value());
    BOOST_TEST(history.value().size() == 3000UL);
}

BOOST_AUTO_TEST_SUITE(connect_okx)

BOOST_AUTO_TEST_CASE(order_manipulation) {
    boost::asio::io_context ioc;
    net::co_spawn(ioc, create_and_cancel_order(ioc), utils::exception_handler);
    ioc.run();
}

BOOST_AUTO_TEST_CASE(historical_data_sec) {
    boost::asio::io_context ioc;
    net::co_spawn(ioc, get_history_sec1(ioc), utils::exception_handler);
    ioc.run();
}

BOOST_AUTO_TEST_CASE(historical_data_sec_overflow) {
    boost::asio::io_context ioc;
    net::co_spawn(ioc, get_history_sec2(ioc), utils::exception_handler);
    ioc.run();
}

BOOST_AUTO_TEST_CASE(historical_data_min) {
    boost::asio::io_context ioc;
    net::co_spawn(ioc, get_history_min1(ioc), utils::exception_handler);
    ioc.run();
}

BOOST_AUTO_TEST_CASE(historical_data_min_overflow) {
    boost::asio::io_context ioc;
    net::co_spawn(ioc, get_history_min2(ioc), utils::exception_handler);
    ioc.run();
}

BOOST_AUTO_TEST_SUITE_END();