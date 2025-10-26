#include "CLIParser.h"

#include <filesystem>
#include <fstream>
#include <iostream>

#include <boost/json/parse.hpp>
#include <boost/program_options/options_description.hpp>
#include <boost/program_options/parsers.hpp>
#include <boost/program_options/value_semantic.hpp>
#include <boost/program_options/variables_map.hpp>

#include "Trading.h"
#include "utils/Timestamp.h"

namespace po = boost::program_options;

static constexpr std::string CREDENTIALS = "credentials";
static constexpr std::string SECRET_KEY_FIELD = "secret-key";
static constexpr std::string API_KEY_FIELD = "api-key";
static constexpr std::string PASSPHRASE_FIELD = "passphrase";
static constexpr std::string DOWNLOAD_DATA = "download-data";
static constexpr std::string PLAY = "playground";
static constexpr std::string DEMO = "demo";
static constexpr std::string PROD = "prod";

std::optional<std::unique_ptr<Command>> CLIParser::parse(const int argc, char **argv) {
    po::options_description desc("Allowed options");
    desc.add_options()
        ("help", "produce help message")
        ("credentials", po::value<std::string>(), "OKX config file in .json format")
        ("download-data", po::value<std::string>()->implicit_value("1m"), "Download data from bridge after given time")
        ("playground", "Run playground")
        ("demo", "Run demo trading")
        ("prod", "Run production trading");

    po::variables_map vm;
    try {
        po::store(po::parse_command_line(argc, argv, desc), vm);
        po::notify(vm);
    } catch (const po::unknown_option& e) {
        std::cerr << e.what() << std::endl << desc << std::endl;
        return std::nullopt;
    }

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
        return parse_download_data(std::move(conf.value()), vm);
    }
    if (vm.contains(PLAY)) {
        return std::make_unique<Playground>(std::move(conf.value()));
    }
    if (vm.contains(DEMO)) {
        return std::make_unique<Trading>(core::algo::TradingMode::DEMO, std::move(conf.value()));
    }
    if (vm.contains(PROD)) {
        return std::make_unique<Trading>(core::algo::TradingMode::PROD, std::move(conf.value()));
    }

    std::cerr << "Command is not specified" << std::endl;
    std::cerr << desc << std::endl;
    return std::nullopt;
}

std::optional<std::unique_ptr<DownloadData>> CLIParser::parse_download_data(core::BridgeCredentials&& conf, const po::variables_map& vm) {
    const auto& timerange = vm[DOWNLOAD_DATA].as<std::string>();
    const auto time = core::timestamp::parse_timerange(timerange);
    if (!time.has_value()) {
        std::cerr << "Cannot parse timerange: " << timerange << std::endl;
        return std::nullopt;
    }

    return std::make_unique<DownloadData>(std::move(conf), time.value());
}

std::optional<core::BridgeCredentials> CLIParser::parse_credentials(const std::string &filename) {
    std::ifstream file(filename);
    if (!file.is_open()) {
        std::cerr << "Couldn't open file: " << filename << std::endl;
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
    return core::BridgeCredentials(secret_key.data(), api_key.data(), passphrase.data());
}