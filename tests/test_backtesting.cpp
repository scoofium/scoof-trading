#define BOOST_TEST_MODULE backtesting

#include <algo/backtest/BacktestExchange.h>
#include <algo/candle/OhlcvCsvFile.h>

#include <boost/test/included/unit_test.hpp>
#include <boost/json.hpp>
#include <boost/asio/co_spawn.hpp>
#include <boost/asio/io_context.hpp>

#include "utils/Utils.h"

namespace net = boost::asio;

BOOST_AUTO_TEST_SUITE(backtesting)

class EmptyMessage final: public core::algo::CauseMessage {
public:
    [[nodiscard]]
    std::string what() const noexcept override {
        return "";
    }
};

static net::awaitable<void> tick1() {
    std::ifstream file("test_resources/history_10m.csv");
    BOOST_REQUIRE(file.is_open());
    auto candle = core::algo::OhlcvCsvFile::load(file).value();
    file.close();

    core::algo::Wallet balance{
        {core::algo::Currency::EUR, {1000.0, 0, 1000.0}},
        {core::algo::Currency::BTC, {1000.0, 0, 1000.0}}
    };
    auto backtest = core::backtest::BacktestExchange::create(balance, std::move(candle), 20);
    constexpr core::algo::TimeBar bar{1, core::algo::TimeResolution::SEC};

    const auto time = backtest.tick();
    auto c = co_await backtest.candles(core::algo::Instrument::BTC_EUR, bar, time.value(), std::chrono::seconds(20));
    BOOST_CHECK_EQUAL(c.size(), 20UL);
}

static net::awaitable<void> place_order() {
    std::ifstream file("test_resources/history_10m.csv");
    BOOST_REQUIRE(file.is_open());
    auto candle = core::algo::OhlcvCsvFile::load(file).value();
    file.close();

    core::algo::Wallet balance{
            {core::algo::Currency::EUR, {1000.0, 0, 1000.0}},
            {core::algo::Currency::BTC, {1000.0, 0, 1000.0}}
    };
    auto backtest = core::backtest::BacktestExchange::create(balance, std::move(candle), 20);
    auto c = co_await backtest.place_order(std::make_unique<EmptyMessage>(), core::algo::Instrument::BTC_EUR, core::algo::OrderType::BUY, 0.0005, 100);

    [[maybe_unused]]
    const auto _1 = backtest.tick();

    const auto orders = co_await backtest.orders_pending();
    BOOST_CHECK_EQUAL(orders.size(), 1UL);

    const auto details = co_await backtest.order_details(core::algo::Instrument::BTC_EUR, c.ordId);
    BOOST_CHECK_EQUAL(details, core::algo::OrderState::Live);

    const auto order_to_cancel = co_await backtest.place_order(std::make_unique<EmptyMessage>(), core::algo::Instrument::BTC_EUR, core::algo::OrderType::BUY, 11, 100);

    [[maybe_unused]]
    const auto _2 = backtest.tick();

    const auto orders2 = co_await backtest.orders_pending();
    BOOST_CHECK_EQUAL(orders2.size(), 1UL);

    const auto details1 = co_await backtest.order_details(core::algo::Instrument::BTC_EUR, order_to_cancel.ordId);
    BOOST_CHECK_EQUAL(details1, core::algo::OrderState::Canceled);
}

BOOST_AUTO_TEST_CASE(get_candles) {
    boost::asio::io_context ioc;
    net::co_spawn(ioc, tick1, utils::exception_handler);
    ioc.run();
}

BOOST_AUTO_TEST_CASE(order) {
    boost::asio::io_context ioc;
    net::co_spawn(ioc, place_order, utils::exception_handler);
    ioc.run();
}

BOOST_AUTO_TEST_SUITE_END();