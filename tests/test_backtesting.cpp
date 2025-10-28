#define BOOST_TEST_MODULE backtesting

#include <algo/backtest/BacktestExchange.h>
#include <algo/candle/OhlcvCsvFile.h>
#include <boost/test/included/unit_test.hpp>

#include <boost/test/included/unit_test.hpp>
#include <boost/json.hpp>
#include <boost/asio/co_spawn.hpp>
#include <boost/asio/io_context.hpp>
#include "utils/Utils.h"

namespace net = boost::asio;

BOOST_AUTO_TEST_SUITE(backtesting)

static net::awaitable<void> backtest1() {
    std::ifstream file("test_resources/history_10m.csv");
    BOOST_REQUIRE(file.is_open());
    auto candle = core::algo::OhlcvCsvFile::load(file).value();
    file.close();

    const auto time = candle.timestamp(20);
    constexpr core::algo::Balance balance{1000.0, 0, 1000.0};
    auto backtest = core::backtest::BacktestExchange::create_connection(balance, std::move(candle));
    constexpr core::algo::TimeBar bar{1, core::algo::TimeResolution::SEC};

    auto c = co_await backtest.candles(core::algo::Instrument::BTC_EUR, bar, time, std::chrono::seconds(20));
    BOOST_CHECK_EQUAL(c.size(), 20UL);
}

BOOST_AUTO_TEST_CASE(load) {
    boost::asio::io_context ioc;
    net::co_spawn(ioc, backtest1, utils::exception_handler);
    ioc.run();
}

BOOST_AUTO_TEST_SUITE_END();