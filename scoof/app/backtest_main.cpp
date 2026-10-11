// The robot's backtest: the strategy scoof_robot trades live, set up the same way, run over
// files of past trades on a simulated venue, as robot::run_backtest() describes. See
// backtest_robot/BacktestOptions.h for the options.
//
// It connects to no venue, but reads the venues' saved instrument lists as their loaders do,
// so that the instrument backtested is the one traded live.

#include <array>
#include <expected>
#include <format>
#include <print>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "backtest_robot/BacktestOptions.h"
#include "backtest_robot/BacktestRunner.h"
#include "backtest_robot/BacktestVenue.h"
#include "backtest_robot/InstrumentsError.h"
#include "bybit/instrument/InstrumentLoader.h"
#include "bybit/instrument/Symbology.h"
#include "common/instrument/SavedInstrumentsError.h"
#include "domain/Currencies.h"
#include "okx/instrument/ContractSizes.h"
#include "okx/instrument/InstrumentLoader.h"
#include "okx/instrument/Symbology.h"

namespace {
    using scoof::InstrumentId;
    using scoof::Instruments;
    using scoof::robot::InstrumentsErrc;
    using scoof::robot::InstrumentsError;
    using Responses = std::span<const std::string_view>;

    // A saved response a venue's loader could not read, as the backtest says it.
    InstrumentsError not_a_list(const scoof::adapter::SavedInstrumentsError& error) {
        return InstrumentsError{InstrumentsErrc::invalid_response, std::format("file {}: {}", error.response + 1, error.detail)};
    }

    // Bybit's saved pages are read as of the category the instrument's id names.
    std::expected<void, InstrumentsError> read_bybit(const InstrumentId& instrument, const Responses responses, Instruments& instruments) {
        const auto symbol = scoof::adapter::bybit::bybit_symbol(instrument);
        if (!symbol) {
            return std::unexpected(InstrumentsError{InstrumentsErrc::invalid_instrument, std::format("{} is no Bybit instrument id, as BTCUSDT-LINEAR.BYBIT", instrument.value())});
        }
        scoof::Currencies currencies;
        scoof::adapter::bybit::InstrumentLoader loader({}, instruments, currencies);
        return loader.read_saved(symbol->category, responses).transform([](const auto&) {}).transform_error(not_a_list);
    }

    // OKX's linear contracts come out sized in the base currency, as the live robot trades
    // them; what a contract is worth is only its clients' to know.
    std::expected<void, InstrumentsError> read_okx(const InstrumentId& instrument, const Responses responses, Instruments& instruments) {
        if (!scoof::adapter::okx::inst_id(instrument)) {
            return std::unexpected(InstrumentsError{InstrumentsErrc::invalid_instrument, std::format("{} is no OKX instrument id, as BTC-USDT-SWAP.OKX", instrument.value())});
        }
        scoof::Currencies currencies;
        scoof::adapter::okx::ContractSizes sizes;
        scoof::adapter::okx::InstrumentLoader loader({}, instruments, currencies, sizes);
        return loader.read_saved(responses).transform([](const auto&) {}).transform_error(not_a_list);
    }
}

int main(const int argc, char** argv) {
    const std::vector<std::string_view> args(argv + 1, argv + argc);
    const auto options = scoof::robot::parse_backtest_options(args);
    if (!options) {
        std::println(stderr, "error: {}\n{}", options.error().detail, scoof::robot::BACKTEST_USAGE);
        return 2;
    }
    if (options->help) {
        std::println("{}", scoof::robot::BACKTEST_USAGE);
        return 0;
    }
    // The venues whose saved instruments this program reads: the only place that knows them.
    const std::array venues{
        scoof::robot::BacktestVenue{.venue = "BYBIT", .read = read_bybit},
        scoof::robot::BacktestVenue{.venue = "OKX", .read = read_okx},
    };
    return scoof::robot::run_backtest(*options, venues);
}
