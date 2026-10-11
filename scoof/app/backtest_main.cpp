// The robot's backtest: the strategy scoof_robot trades live, set up the same way, run over
// files of past trades on a simulated venue, as robot::run_backtest() describes. See
// backtest_robot/BacktestOptions.h for the options.

#include <print>
#include <string_view>
#include <vector>

#include "backtest_robot/BacktestOptions.h"
#include "backtest_robot/BacktestRunner.h"

int main(const int argc, char** argv) {
    const std::vector<std::string_view> args(argv + 1, argv + argc);
    const auto options = scoof::robot::parse_backtest_options(args);
    if (!options) {
        std::println(stderr, "error: {}\n{}", options.error(), scoof::robot::BACKTEST_USAGE);
        return 2;
    }
    if (options->help) {
        std::println("{}", scoof::robot::BACKTEST_USAGE);
        return 0;
    }
    return scoof::robot::run_backtest(*options);
}
