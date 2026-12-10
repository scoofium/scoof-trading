// The trading robot: a strategy, venue-independent, run live on the venue asked for, as
// robot::run_robot() describes. Demo trading by default; real money only with
// --confirm-mainnet. See robot/live/RobotOptions.h for the options.
//
// The API key is read from the environment, never the command line, which other users see:
//   bybit: BYBIT_API_KEY, BYBIT_API_SECRET
//   okx:   OKX_API_KEY, OKX_API_SECRET, OKX_API_PASSPHRASE
// and so are the credentials of the database --tsdb names, if it asks for any:
//   SCOOF_TSDB_TOKEN, or SCOOF_TSDB_USER and SCOOF_TSDB_PASSWORD

#include <cstdlib>
#include <expected>
#include <format>
#include <memory>
#include <optional>
#include <print>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "connect/io/IOContext.h"
#include "live/binance/BinanceVenue.h"
#include "live/bybit/BybitVenue.h"
#include "live/okx/OkxVenue.h"
#include "output/report/AsyncReporter.h"
#include "output/report/ReportLevel.h"
#include "output/sink/FileMode.h"
#include "output/sink/FileSink.h"
#include "output/sink/StdoutSink.h"
#include "robot/Robot.h"
#include "robot/live/RobotOptions.h"
#include "robot/live/RobotRunner.h"
#include "robot/live/RobotVenue.h"
#include "robot/setup/OptionErrc.h"
#include "robot/setup/OptionError.h"
#include "robot/strategy/StrategyRegistry.h"
#include "robot/tsdb/TsdbAddon.h"
#include "scoof/strategy/BuiltinStrategies.h"
#include "tsdb/questdb/QuestDb.h"

namespace {
    // The venues this program trades on, by name: the only place that knows them all.
    [[nodiscard]]
    std::optional<scoof::robot::RobotVenue> make_venue(const std::string_view name, const scoof::io::IOContext& context) {
        using Types = scoof::robot::RobotTypes;
        if (name == "binance") {
            return scoof::robot::RobotVenue{.name = "binance",
                                            .default_instrument = "BTCUSDT-LINEAR.BINANCE",
                                            .venue = std::make_unique<Types::apply<scoof::live::binance::BinanceVenue>>(context)};
        }
        if (name == "bybit") {
            return scoof::robot::RobotVenue{.name = "bybit",
                                            .default_instrument = "BTCUSDT-LINEAR.BYBIT",
                                            .venue = std::make_unique<Types::apply<scoof::live::bybit::BybitVenue>>(context)};
        }
        if (name == "okx") {
            return scoof::robot::RobotVenue{.name = "okx",
                                            .default_instrument = "BTC-USDT-SWAP.OKX",
                                            .venue = std::make_unique<Types::apply<scoof::live::okx::OkxVenue>>(context)};
        }
        return std::nullopt;
    }

    // The reporter of the options: to the file --log names, each line stamped with its time and
    // errors in it too, else to the standard output. Why not, if the file cannot be opened.
    [[nodiscard]]
    std::expected<std::unique_ptr<scoof::output::AsyncReporter>, scoof::robot::OptionError> make_reporter(const scoof::robot::RobotOptions& options) {
        using scoof::output::AsyncReporter;
        const auto least = options.quiet ? scoof::output::ReportLevel::info : scoof::output::ReportLevel::detail;
        if (options.log.empty()) {
            return std::make_unique<AsyncReporter>(std::make_unique<scoof::output::StdoutSink>(), AsyncReporter::Options{.least = least});
        }
        return scoof::output::FileSink::open(options.log, scoof::output::FileMode::Append)
            .transform([&](auto&& file) {
                return std::make_unique<AsyncReporter>(std::forward<decltype(file)>(file),
                                                       AsyncReporter::Options{.least = least, .errors = AsyncReporter::Errors::stderr_and_sink, .stamped = true});
            })
            .transform_error([&](const auto& error) {
                return scoof::robot::OptionError{scoof::robot::OptionErrc::unwritable_file, std::format("--log {}: {}", options.log, error.message())};
            });
    }

    // The value of the environment variable `name`, or empty when it is not set.
    std::string from_environment(const char* name) {
        const char* value = std::getenv(name);
        return value != nullptr ? std::string(value) : std::string();
    }

    // What writes to the database --tsdb names, if it names one: a QuestDB, the one database
    // the program knows.
    scoof::robot::RobotAddonFactory tsdb_addon(const scoof::robot::RobotOptions& options, const scoof::io::IOContext& context) {
        if (options.tsdb_host.empty()) {
            return {};
        }
        scoof::ilp::IlpOptions tsdb;
        tsdb.username = from_environment("SCOOF_TSDB_USER");
        tsdb.password = from_environment("SCOOF_TSDB_PASSWORD");
        tsdb.token = from_environment("SCOOF_TSDB_TOKEN");
        return scoof::robot::tsdb_addon(context, std::make_shared<const scoof::tsdb::questdb::QuestDb>(), {.host = options.tsdb_host, .port = options.tsdb_port},
                                        std::move(tsdb), {.table_prefix = options.tsdb_prefix}, {.market = options.tsdb_market});
    }
}

int main(const int argc, char** argv) {
    // The strategies this program offers, and what it says when asked wrong.
    const scoof::robot::StrategyRegistry& strategies = scoof::strategies::builtin_strategies();
    const auto usage = [&] {
        return std::format("usage: scoof_robot [options]\n{}\n  venues: binance, bybit, okx, each with an instrument of its own traded by default,\n"
                           "          BTCUSDT-LINEAR.BINANCE, BTCUSDT-LINEAR.BYBIT and BTC-USDT-SWAP.OKX\n"
                           "  strategy files: scoof/config/ has one of each strategy, as\n"
                           "          {{\"strategy\": \"emacross\", \"params\": {{\"qty\": 0.001, \"fast\": 9, \"slow\": 21}}}}\n{}",
                           scoof::robot::USAGE, strategies.usage());
    };
    const std::vector<std::string_view> args(argv + 1, argv + argc);
    const auto options = scoof::robot::parse_options(args);
    if (!options) {
        std::println(stderr, "error: {}\n{}", options.error().detail, usage());
        return 2;
    }
    if (options->help) {
        std::println("{}", usage());
        return 0;
    }

    // What the robot and its strategy say goes to the console, or the file --log names: every
    // bar too, unless --quiet. From a thread of its own, so that trading never waits for it;
    // errors are always shown on the console at once. Before the venue, whose events say what
    // they tell to it, so that it outlives them.
    auto reporter = make_reporter(*options);
    if (!reporter) {
        std::println(stderr, "error: {}", reporter.error().detail);
        return 2;
    }
    // The loop first, so that it outlives the venue, whose clients run on it.
    const scoof::io::IOContext context;
    const auto venue = make_venue(options->venue, context);
    if (!venue) {
        std::println(stderr, "error: no venue {}: binance, bybit or okx\n{}", options->venue, usage());
        return 2;
    }
    return scoof::robot::run_robot(context, *venue, *options, **reporter, strategies, tsdb_addon(*options, context));
}
