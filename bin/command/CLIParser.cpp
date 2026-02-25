#include "CLIParser.h"

#include <filesystem>
#include <fstream>
#include <iostream>

#include <boost/program_options/options_description.hpp>
#include <boost/program_options/parsers.hpp>
#include <boost/program_options/value_semantic.hpp>
#include <boost/program_options/variables_map.hpp>

#include <boost/log/trivial.hpp>
#include <boost/log/utility/setup/file.hpp>
#include <boost/log/utility/setup/common_attributes.hpp>

#include "DownloadData.h"
#include "LogSettings.h"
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
static constexpr std::string LOG = "log";

namespace logging = boost::log;

static void disable_logging() {
    logging::core::get()->set_logging_enabled(false);
}

[[nodiscard]]
static bool initialize_logging(const LogSettings& settings) {
    if (settings.level().level == 0) {
        disable_logging();
        return true;
    }

    logging::add_file_log(
        logging::keywords::file_name = settings.file().name,
        logging::keywords::format = "[%TimeStamp%] [%ThreadID%] [%Severity%] %Message%"
    );

    boost::log::trivial::severity_level level{};
    switch (const auto l = settings.level().level) {
        case 1: level = boost::log::trivial::severity_level::fatal; break;
        case 2: level = boost::log::trivial::severity_level::error; break;
        case 3: level = boost::log::trivial::severity_level::warning; break;
        case 4: level = boost::log::trivial::severity_level::info; break;
        case 5: level = boost::log::trivial::severity_level::debug; break;
        case 6: level = boost::log::trivial::severity_level::trace; break;
        default: {
            std::cerr << "unknown log level: " << l << std::endl;
            return false;
        }
    }

    logging::core::get()->set_filter(logging::trivial::severity >= level);
    logging::add_common_attributes();
    return true;
}


std::optional<std::unique_ptr<Command>> CLIParser::parse(const int argc, char **argv) {
    po::options_description desc("Allowed options");
    desc.add_options()
        ("help", "produce help message")
        ("credentials", po::value<std::string>(), "Bybit config file in .json format")
        ("download-data", po::value<std::string>()->implicit_value("1m"), "Download data from bridge after given time")
        ("demo", "Run demo trading")
        ("prod", "Run production trading")
        ("backtest", po::value<std::string>(), "Run backtest trading")
        ("log", po::value<std::string>(), "Enable & set logging settings");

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

    if (vm.contains(LOG)) {
        const auto& log = vm[LOG].as<std::string>();
        const auto log_settings = LogSettings::parse_pairs(log);
        if (!log_settings.has_value()) {
            std::cerr << "Log settings error: " << log_settings.error().what() << std::endl;
            return std::nullopt;
        }

        if (!initialize_logging(log_settings.value())) {
            return std::nullopt;
        }

    } else {
        disable_logging();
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