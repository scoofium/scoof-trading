#include "Config.h"

#include <fstream>
#include <iostream>
#include <boost/json/parse.hpp>
#include <boost/json/parse_into.hpp>
#include <boost/json/string_view.hpp>
#include <boost/program_options/options_description.hpp>
#include <boost/program_options/parsers.hpp>
#include <boost/program_options/value_semantic.hpp>
#include <boost/program_options/variables_map.hpp>

namespace po = boost::program_options;

static constexpr std::string OKX_CONF = "okx-config";
static constexpr std::string SECRET_KEY_FIELD = "secret-key";
static constexpr std::string API_KEY_FIELD = "api-key";
static constexpr std::string PASSPHRASE_FIELD = "passphrase";

std::optional<Config> Config::parse(const int argc, char **argv) {
    po::options_description desc("Allowed options");
    desc.add_options()
        ("help", "produce help message")
        ("okx-config", po::value<std::string>(), "OKX config file in .json format");

    po::variables_map vm;
    po::store(po::parse_command_line(argc, argv, desc), vm);
    po::notify(vm);

    if (argc <= 1 || vm.contains("help")) {
        std::cout << desc << std::endl;
        return std::nullopt;
    }

    if (!vm.contains(OKX_CONF)) {
        std::cerr << "OKX config is not specified" << std::endl;
        std::cerr << desc << std::endl;
        return std::nullopt;
    }

    const auto& filename = vm[OKX_CONF].as<std::string>();
    return parse_json(filename);
}

std::optional<Config> Config::parse_json(const std::string &filename) {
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
    return Config(secret_key.data(), api_key.data(), passphrase.data());
}