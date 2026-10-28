// The trading robot: a strategy, venue-independent, run live on the venue asked for, as
// robot::run_robot() describes. Demo trading by default; real money only with
// --confirm-mainnet. See robot/live/RobotOptions.h for the options.
//
// The API key is read from the environment, never the command line, which other users see:
//   bybit: BYBIT_API_KEY, BYBIT_API_SECRET
//   okx:   OKX_API_KEY, OKX_API_SECRET, OKX_API_PASSPHRASE
// and so is the password of the Redis server --redis names, if it asks for one:
//   SCOOF_REDIS_PASSWORD, and SCOOF_REDIS_USER for a user other than "default"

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

#include "io/IOContext.h"
#include "live/bybit/BybitVenue.h"
#include "live/okx/OkxVenue.h"
#include "output/sink/FileMode.h"
#include "output/sink/FileSink.h"
#include "output/sink/StdoutSink.h"
#include "robot/live/RobotOptions.h"
#include "robot/live/RobotRunner.h"
#include "robot/live/RobotVenue.h"
#include "robot/redis/RedisAddon.h"
#include "robot/report/AsyncReporter.h"
#include "robot/report/ReportLevel.h"
#include "robot/setup/OptionErrc.h"
#include "robot/setup/OptionError.h"
#include "robot/strategy/StrategyRegistry.h"
#include "scoof/strategy/BuiltinStrategies.h"

namespace {
    // The venues this program trades on, by name: the only place that knows them all.
    std::optional<scoof::robot::RobotVenue> make_venue(const std::string_view name, const scoof::io::IOContext& context) {
        using scoof::Bar;
        using scoof::FundingRate;
        using scoof::OrderBookDeltas;
        using scoof::QuoteTick;
        using scoof::TradeTick;
        if (name == "bybit") {
            return scoof::robot::RobotVenue{.name = "bybit",
                                            .default_instrument = "BTCUSDT-LINEAR.BYBIT",
                                            .venue = std::make_unique<scoof::live::bybit::BybitVenue<QuoteTick, TradeTick, Bar, OrderBookDeltas, FundingRate>>(context)};
        }
        if (name == "okx") {
            return scoof::robot::RobotVenue{.name = "okx",
                                            .default_instrument = "BTC-USDT-SWAP.OKX",
                                            .venue = std::make_unique<scoof::live::okx::OkxVenue<QuoteTick, TradeTick, Bar, OrderBookDeltas, FundingRate>>(context)};
        }
        return std::nullopt;
    }

    // The reporter of the options: to the file --log names, each line stamped with its time and
    // errors in it too, else to the standard output. Why not, if the file cannot be opened.
    std::expected<std::unique_ptr<scoof::robot::AsyncReporter>, scoof::robot::OptionError> make_reporter(const scoof::robot::RobotOptions& options) {
        using scoof::robot::AsyncReporter;
        const auto least = options.quiet ? scoof::robot::ReportLevel::info : scoof::robot::ReportLevel::detail;
        if (options.log.empty()) {
            return std::make_unique<AsyncReporter>(std::make_unique<scoof::output::StdoutSink>(), AsyncReporter::Options{.least = least});
        }
        auto file = scoof::output::FileSink::open(options.log, scoof::output::FileMode::Append);
        if (!file) {
            return std::unexpected(scoof::robot::OptionError{scoof::robot::OptionErrc::unwritable_file, std::format("--log {}: {}", options.log, file.error().message())});
        }
        return std::make_unique<AsyncReporter>(std::move(*file),
                                               AsyncReporter::Options{.least = least, .errors = AsyncReporter::Errors::stderr_and_sink, .stamped = true});
    }

    // The value of the environment variable `name`, or `fallback` when it is not set.
    std::string from_environment(const char* name, std::string fallback) {
        const char* value = std::getenv(name);
        return value != nullptr && *value != '\0' ? std::string(value) : std::move(fallback);
    }

    // What publishes to the Redis server --redis names, if it names one.
    scoof::robot::RobotAddonFactory redis_addon(const scoof::robot::RobotOptions& options, const scoof::io::IOContext& context) {
        if (options.redis_host.empty()) {
            return {};
        }
        scoof::redis::RedisOptions redis;
        redis.client_name = "scoof_robot";
        redis.username = from_environment("SCOOF_REDIS_USER", redis.username);
        redis.password = from_environment("SCOOF_REDIS_PASSWORD", "");
        return scoof::robot::redis_addon(context, {.host = options.redis_host, .port = options.redis_port}, std::move(redis), {.prefix = options.redis_prefix});
    }
}

int main(const int argc, char** argv) {
    // The strategies this program offers, and what it says when asked wrong.
    const scoof::robot::StrategyRegistry& strategies = scoof::strategies::builtin_strategies();
    const auto usage = [&] {
        return std::format("usage: scoof_robot [options]\n{}\n  venues: bybit, okx, each with an instrument of its own traded by default,\n"
                           "          BTCUSDT-LINEAR.BYBIT and BTC-USDT-SWAP.OKX\n"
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
        std::println(stderr, "error: no venue {}: bybit or okx\n{}", options->venue, usage());
        return 2;
    }
    return scoof::robot::run_robot(context, *venue, *options, **reporter, strategies, redis_addon(*options, context));
}
