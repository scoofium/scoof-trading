#include "Command.h"

#include <filesystem>
#include <fstream>
#include <iostream>

#include "boost/log/trivial.hpp"
#include "connector/okx/OkxConnector.h"
#include "utils/Timestamp.h"

boost::asio::awaitable<void> DownloadData::exec() {
    auto connector = co_await core::okx::OkxConnector::create_demo_connection(m_credentials);
    auto history_aw = connector.history_candles("BTC-USDT", m_timerange);
    if (!std::filesystem::exists(".data")) {
        std::filesystem::create_directory(".data");
        std::filesystem::create_directory(".data/history");
    }

    const auto file_name = std::format(".data/history/history_{}.csv", core::timestamp::get_current_time_iso());
    std::ofstream fstream(file_name);
    if (!fstream.is_open()) {
        throw std::runtime_error("Failed to open file " + file_name);
    }

    const auto history = co_await std::move(history_aw);
    if (!history.has_value()) {
        BOOST_LOG_TRIVIAL(error) << "Server sent error: \"" << history.error().what() << '"';
        std::cerr << "Couldn't download data" << std::endl;
        co_return;
    }

    history->to_csv(fstream);
    std::cout << "Data saved to " << file_name << std::endl;
}

boost::asio::awaitable<void> Playground::exec() {
    auto connector = co_await core::okx::OkxConnector::create_demo_connection(m_credentials);
    const auto balance = co_await connector.balance("TON");
    if (!balance.has_value()) {
        BOOST_LOG_TRIVIAL(error) << "Server sent error: \"" << balance.error().what() << '"';
        std::cerr << "Couldn't get balance" << std::endl;
        co_return;
    }

    std::cout << balance.value() << std::endl;

    const auto order = co_await connector.place_order("BTC-USDT", core::okx::OkxOrderType::BUY, 0.001, 100000);
    std::cout << order << std::endl;

    const auto order_history = co_await connector.orders_history("SPOT");
    std::cout << order_history << std::endl;
}