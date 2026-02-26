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
    auto c = co_await backtest.candles(core::algo::Instrument::BTC_USDT, bar, time.value(), std::chrono::seconds(20));
    BOOST_CHECK_EQUAL(c.size(), 20UL);
}

static net::awaitable<void> place_order0() {
    std::ifstream file("test_resources/history_10m.csv");
    BOOST_REQUIRE(file.is_open());
    auto candle = core::algo::OhlcvCsvFile::load(file).value();
    file.close();

    core::algo::Wallet balance{
            {core::algo::Currency::EUR, {1000.0, 0, 1000.0}},
            {core::algo::Currency::BTC, {1000.0, 0, 1000.0}}
    };

    auto backtest = core::backtest::BacktestExchange::create(balance, std::move(candle), 20);
    auto c = co_await backtest.place_order(std::make_unique<EmptyMessage>(), core::algo::Instrument::BTC_USDT, core::algo::OrderType::BUY, 0.0005, 100);

    [[maybe_unused]]
    const auto _1 = backtest.tick();

    const auto orders = co_await backtest.orders_pending();
    BOOST_CHECK_EQUAL(orders.size(), 1UL);

    const auto details = co_await backtest.order_details(core::algo::Instrument::BTC_USDT, c.ordId);
    BOOST_CHECK_EQUAL(details, core::algo::OrderState::Live);

    const auto order_to_cancel = co_await backtest.place_order(std::make_unique<EmptyMessage>(), core::algo::Instrument::BTC_USDT, core::algo::OrderType::BUY, 11, 100);

    [[maybe_unused]]
    const auto _2 = backtest.tick();

    const auto orders2 = co_await backtest.orders_pending();
    BOOST_CHECK_EQUAL(orders2.size(), 1UL);

    const auto details1 = co_await backtest.order_details(core::algo::Instrument::BTC_USDT, order_to_cancel.ordId);
    BOOST_CHECK_EQUAL(details1, core::algo::OrderState::Canceled);

    const auto btc_bal = co_await backtest.balance(core::algo::Currency::BTC);

    BOOST_CHECK_EQUAL(btc_bal.balance, 1000.0);
    BOOST_CHECK_EQUAL(btc_bal.available_balance, 1000.0);
    BOOST_CHECK_EQUAL(btc_bal.frozen_balance, 0.0);

    const auto eur_bal = co_await backtest.balance(core::algo::Currency::EUR);
    BOOST_CHECK_EQUAL(eur_bal.balance, 1000.0);
    BOOST_CHECK_EQUAL(eur_bal.available_balance, 1000.0-0.0005*100);
    BOOST_CHECK_EQUAL(eur_bal.frozen_balance, 0.0005*100);

    const auto canceled = co_await backtest.cancel_order(core::algo::Instrument::BTC_USDT, c.ordId);
    BOOST_CHECK_EQUAL(canceled, c.ordId);

    const auto eur_bal1 = co_await backtest.balance(core::algo::Currency::EUR);
    BOOST_CHECK_EQUAL(eur_bal1.balance, 1000.0);
    BOOST_CHECK_EQUAL(eur_bal1.available_balance, 1000.0);
    BOOST_CHECK_EQUAL(eur_bal1.frozen_balance, 0.0);
}

static net::awaitable<void> place_order1() {
    std::ifstream file("test_resources/history_10m.csv");
    BOOST_REQUIRE(file.is_open());
    auto candle = core::algo::OhlcvCsvFile::load(file).value();
    file.close();

    core::algo::Wallet balance{
        {core::algo::Currency::EUR, {1000.0, 0, 1000.0}},
        {core::algo::Currency::BTC, {1000.0, 0, 1000.0}}
    };

    constexpr std::double_t btc_amount = 0.0005;
    constexpr std::double_t btc_price = 100;

    auto backtest = core::backtest::BacktestExchange::create(balance, std::move(candle), 20);
    auto c = co_await backtest.place_order(std::make_unique<EmptyMessage>(), core::algo::Instrument::BTC_USDT, core::algo::OrderType::SELL, btc_amount, btc_price);

    [[maybe_unused]]
    const auto _1 = backtest.tick();

    const auto orders = co_await backtest.orders_pending();
    BOOST_CHECK_EQUAL(orders.size(), 0UL);

    const auto details = co_await backtest.order_details(core::algo::Instrument::BTC_USDT, c.ordId);
    BOOST_CHECK_EQUAL(details, core::algo::OrderState::Filled);

    const auto btc_bal = co_await backtest.balance(core::algo::Currency::BTC);
    BOOST_CHECK_EQUAL(btc_bal.balance, 1000.0-btc_amount);
    BOOST_CHECK_EQUAL(btc_bal.available_balance, 1000.0-btc_amount);
    BOOST_CHECK_EQUAL(btc_bal.frozen_balance, 0.0);

    const auto eur_bal = co_await backtest.balance(core::algo::Currency::EUR);
    BOOST_TEST(eur_bal.balance, 1000.0+(btc_amount*btc_price));
    BOOST_CHECK_EQUAL(eur_bal.available_balance, 1000.0+(btc_amount*btc_price));
    BOOST_CHECK_EQUAL(eur_bal.frozen_balance, 0.0);
}

BOOST_AUTO_TEST_CASE(get_candles) {
    boost::asio::io_context ioc;
    net::co_spawn(ioc, tick1, utils::exception_handler);
    ioc.run();
}

BOOST_AUTO_TEST_CASE(order0, *boost::unit_test::tolerance(0.000001)) {
    boost::asio::io_context ioc;
    net::co_spawn(ioc, place_order0, utils::exception_handler);
    ioc.run();
}

BOOST_AUTO_TEST_CASE(order1, *boost::unit_test::tolerance(0.000001)) {
    boost::asio::io_context ioc;
    net::co_spawn(ioc, place_order1, utils::exception_handler);
    ioc.run();
}

BOOST_AUTO_TEST_SUITE_END();