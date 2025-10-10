#include "Command.h"

#include <filesystem>
#include <fstream>
#include <iostream>

#include "net/HttpClient.h"
#include "connector/okx/OkxConnector.h"
#include "utils/Timestamp.h"

#include <boost/json/parse.hpp>
#include <boost/program_options/options_description.hpp>
#include <boost/program_options/parsers.hpp>
#include <boost/program_options/value_semantic.hpp>
#include <boost/program_options/variables_map.hpp>

namespace po = boost::program_options;

static constexpr std::string CREDENTIALS = "credentials";
static constexpr std::string SECRET_KEY_FIELD = "secret-key";
static constexpr std::string API_KEY_FIELD = "api-key";
static constexpr std::string PASSPHRASE_FIELD = "passphrase";
static constexpr std::string DOWNLOAD_DATA = "download-data";

std::optional<std::unique_ptr<Command>> Command::parse(const int argc, char **argv) {
    po::options_description desc("Allowed options");
    desc.add_options()
        ("help", "produce help message")
        ("credentials", po::value<std::string>(), "OKX config file in .json format")
        ("download-data", po::value<std::string>()->implicit_value("1m"), "Download data from bridge after given time");

    po::variables_map vm;
    po::store(po::parse_command_line(argc, argv, desc), vm);
    po::notify(vm);

    if (argc <= 1 || vm.contains("help")) {
        std::cout << desc << std::endl;
        return std::nullopt;
    }

    if (!vm.contains(CREDENTIALS) || vm[CREDENTIALS].as<std::string>().empty()) {
        std::cerr << "OKX config is not specified" << std::endl;
        std::cerr << desc << std::endl;
        return std::nullopt;
    }

    const auto& filename = vm[CREDENTIALS].as<std::string>();
    auto conf = parse_credentials(filename);
    if (!conf.has_value()) {
        return std::nullopt;
    }

    if (vm.contains(DOWNLOAD_DATA)) {
        const auto& timerange = vm[DOWNLOAD_DATA].as<std::string>();
        const auto time = core::timestamp::parse_timerange(timerange);
        if (!time.has_value()) {
            std::cerr << "Cannot parse timerange: " << timerange << std::endl;
            return std::nullopt;
        }

        return std::make_unique<DownloadData>(std::move(conf.value()), time.value());
    }

    std::cerr << "Command is not specified" << std::endl;
    std::cerr << desc << std::endl;
    return std::nullopt;
}

std::optional<BridgeCredentials> Command::parse_credentials(const std::string &filename) {
    std::ifstream file(filename);
    if (!file.is_open()) {
        std::cerr << "Coudn't open file: " << filename << std::endl;
        return std::nullopt;
    }
    const auto json_file = boost::json::parse(file);
    if (!json_file.is_object()) {
        std::cerr << "Config file isn't consistent state" << std::endl;
        return std::nullopt;
    }
    const auto& json_obj = json_file.as_object();
    if (!json_obj.contains(SECRET_KEY_FIELD)) {
        std::cerr << '"' << SECRET_KEY_FIELD << '"' << " field is not defined" << std::endl;
        return std::nullopt;
    }
    if (!json_obj.contains(API_KEY_FIELD)) {
        std::cerr << '"' << API_KEY_FIELD << '"' << " field is not defined" << std::endl;
        return std::nullopt;
    }
    if (!json_obj.contains(PASSPHRASE_FIELD)) {
        std::cerr << '"' << PASSPHRASE_FIELD << '"' << " field is not defined" << std::endl;
    }

    const auto& secret_key = json_obj.at(SECRET_KEY_FIELD).as_string();
    const auto& api_key = json_obj.at(API_KEY_FIELD).as_string();
    const auto& passphrase = json_obj.at(PASSPHRASE_FIELD).as_string();
    return BridgeCredentials(secret_key.data(), api_key.data(), passphrase.data());
}

boost::asio::awaitable<void> DownloadData::exec() {
    auto session = co_await core::HttpClient::create("eea.okx.com", "443");
    const core::okx::OkxConnector connector(session, m_credentials.secret_key(), m_credentials.api_key(), m_credentials.passphrase());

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