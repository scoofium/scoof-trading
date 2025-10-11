#include "Command.h"

#include <filesystem>
#include <fstream>
#include <iostream>

#include "connector/okx/OkxConnector.h"
#include "utils/Timestamp.h"

boost::asio::awaitable<void> DownloadData::exec() {
    auto connector = co_await core::okx::OkxConnector::create(m_credentials);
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
    history.to_csv(fstream);

    std::cout << "Data saved to " << file_name << std::endl;
}

boost::asio::awaitable<void> Playground::exec() {
    auto connector = co_await core::okx::OkxConnector::create(m_credentials);
    const auto balance = co_await connector.balance("USDT");
    std::cout << balance << std::endl;
}