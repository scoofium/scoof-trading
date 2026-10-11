// The trading robot: a strategy, venue-independent, run live on the venue asked for, as
// robot::run_robot() describes. Demo trading by default; real money only with
// --confirm-mainnet. See scoof/live_robot/RobotOptions.h for the options.
//
// The API key is read from the environment, never the command line, which other users see:
//   bybit: BYBIT_API_KEY, BYBIT_API_SECRET
//   okx:   OKX_API_KEY, OKX_API_SECRET, OKX_API_PASSPHRASE

#include <memory>
#include <optional>
#include <print>
#include <string_view>
#include <vector>

#include "io/IOContext.h"
#include "live/bybit/BybitVenue.h"
#include "live/okx/OkxVenue.h"
#include "scoof/live_robot/RobotOptions.h"
#include "scoof/live_robot/RobotRunner.h"
#include "scoof/live_robot/RobotVenue.h"
#include "scoof/report/ConsoleReporter.h"
#include "scoof/report/ReportLevel.h"
#include "scoof/strategy/BuiltinStrategies.h"

namespace {
    // The venues this program trades on, by name: the only place that knows them all.
    std::optional<scoof::robot::RobotVenue> make_venue(const std::string_view name, const scoof::io::IOContext& context) {
        using scoof::Bar;
        using scoof::QuoteTick;
        using scoof::TradeTick;
        if (name == "bybit") {
            return scoof::robot::RobotVenue{.name = "bybit",
                                            .default_instrument = "BTCUSDT-LINEAR.BYBIT",
                                            .venue = std::make_unique<scoof::live::bybit::BybitVenue<QuoteTick, TradeTick, Bar>>(context)};
        }
        if (name == "okx") {
            return scoof::robot::RobotVenue{.name = "okx",
                                            .default_instrument = "BTC-USDT-SWAP.OKX",
                                            .venue = std::make_unique<scoof::live::okx::OkxVenue<QuoteTick, TradeTick, Bar>>(context)};
        }
        return std::nullopt;
    }
}

int main(const int argc, char** argv) {
    const std::vector<std::string_view> args(argv + 1, argv + argc);
    const auto options = scoof::robot::parse_options(args);
    if (!options) {
        std::println(stderr, "error: {}\n{}\n{}", options.error().detail, scoof::robot::USAGE, scoof::robot::builtin_strategies().usage());
        return 2;
    }
    if (options->help) {
        std::println("{}\n{}", scoof::robot::USAGE, scoof::robot::builtin_strategies().usage());
        return 0;
    }

    // The loop first, so that it outlives the venue, whose clients run on it.
    const scoof::io::IOContext context;
    const auto venue = make_venue(options->venue, context);
    if (!venue) {
        std::println(stderr, "error: no venue {}: bybit or okx\n{}\n{}", options->venue, scoof::robot::USAGE, scoof::robot::builtin_strategies().usage());
        return 2;
    }
    // What the robot and its strategy say goes to the console: every bar too, unless --quiet.
    scoof::robot::ConsoleReporter reporter(options->quiet ? scoof::robot::ReportLevel::info : scoof::robot::ReportLevel::detail);
    return scoof::robot::run_robot(context, *venue, *options, reporter);
}
