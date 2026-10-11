// The trading robot: a strategy, venue-independent, run live on the venue asked for, as
// robot::run_robot() describes. Demo trading by default; real money only with
// --confirm-mainnet. See live_robot/RobotOptions.h for the options.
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
#include "live_robot/RobotOptions.h"
#include "live_robot/RobotRunner.h"
#include "live_robot/RobotVenue.h"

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
        std::println(stderr, "error: {}\n{}", options.error().detail, scoof::robot::USAGE);
        return 2;
    }
    if (options->help) {
        std::println("{}", scoof::robot::USAGE);
        return 0;
    }

    // The loop first, so that it outlives the venue, whose clients run on it.
    const scoof::io::IOContext context;
    const auto venue = make_venue(options->venue, context);
    if (!venue) {
        std::println(stderr, "error: no venue {}: bybit or okx\n{}", options->venue, scoof::robot::USAGE);
        return 2;
    }
    return scoof::robot::run_robot(context, *venue, *options);
}
