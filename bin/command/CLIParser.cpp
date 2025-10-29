#include "CLIParser.h"

#include <filesystem>
#include <fstream>
#include <iostream>

#include <boost/program_options/options_description.hpp>
#include <boost/program_options/parsers.hpp>
#include <boost/program_options/value_semantic.hpp>
#include <boost/program_options/variables_map.hpp>

#include "DownloadData.h"
#include "trade/Trading.h"
#include "trade/Backtest.h"

#include "utils/Timestamp.h"

namespace po = boost::program_options;

static constexpr std::string HELP = "help";
static constexpr std::string CREDENTIALS = "credentials";
static constexpr std::string DOWNLOAD_DATA = "download-data";
static constexpr std::string DEMO = "demo";
static constexpr std::string PROD = "prod";
static constexpr std::string BACKTEST = "backtest";

std::optional<std::unique_ptr<Command>> CLIParser::parse(const int argc, char **argv) {
    po::options_description desc("Allowed options");
    desc.add_options()
        ("help", "produce help message")
        ("credentials", po::value<std::string>(), "OKX config file in .json format")
        ("download-data", po::value<std::string>()->implicit_value("1m"), "Download data from bridge after given time")
        ("demo", "Run demo trading")
        ("prod", "Run production trading")
        ("backtest", po::value<std::string>(), "Run backtest trading");

    po::variables_map vm;
    try {
        const auto parsed_options = po::parse_command_line(argc, argv, desc);
        po::store(parsed_options, vm);
        po::notify(vm);
    } catch (const po::unknown_option& e) {
        std::cerr << e.what() << std::endl << desc << std::endl;
        return std::nullopt;
    }

    if (argc <= 1 || vm.contains(HELP)) {
        std::cout << desc << std::endl;
        return std::nullopt;
    }

    if (!vm.contains(CREDENTIALS) || vm[CREDENTIALS].as<std::string>().empty()) {
        std::cerr << "Credentials are not specified" << std::endl;
        return std::nullopt;
    }

    const auto& filename = vm[CREDENTIALS].as<std::string>();
    std::ifstream file(filename);
    if (!file.is_open()) {
        std::cerr << "Couldn't open file: " << filename << std::endl;
        return std::nullopt;
    }

    auto conf = core::Credentials::load(file);
    if (!conf.has_value()) {
        std::cerr << "Couldn't parse credentials: " << conf.error() << std::endl;
        return std::nullopt;
    }

    if (vm.contains(DOWNLOAD_DATA)) {
        return parse_download_data(std::move(conf.value()), vm);
    }
    if (vm.contains(DEMO)) {
        return std::make_unique<Trading>(core::algo::TradingMode::DEMO, std::move(conf.value()));
    }
    if (vm.contains(PROD)) {
        return std::make_unique<Trading>(core::algo::TradingMode::PROD, std::move(conf.value()));
    }
    if (vm.contains(BACKTEST)) {
        return parse_backtest_opts(std::move(conf.value()), vm);
    }

    std::cerr << "Command is not specified" << std::endl;
    std::cerr << desc << std::endl;
    return std::nullopt;
}

std::optional<std::unique_ptr<Command>> CLIParser::parse_download_data(core::Credentials&& conf, const po::variables_map& vm) {
    const auto& timerange = vm[DOWNLOAD_DATA].as<std::string>();
    const auto time = core::timestamp::parse_timerange(timerange);
    if (!time.has_value()) {
        std::cerr << "Cannot parse timerange: " << timerange << std::endl;
        return std::nullopt;
    }

    return std::make_unique<DownloadData>(std::move(conf), time.value());
}

std::optional<std::unique_ptr<Command>> CLIParser::parse_backtest_opts(core::Credentials &&conf, const boost::program_options::variables_map &vm) {
    auto filename = vm[BACKTEST].as<std::string>();
    return std::make_unique<Backtest>(std::move(conf), std::move(filename));
}
