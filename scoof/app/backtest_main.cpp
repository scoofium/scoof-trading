// The robot's backtest: the strategy scoof_robot trades live, set up the same way, run over
// files of past trades on a simulated venue, as robot::run_backtest() describes. See
// robot/backtest/BacktestOptions.h for the options.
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

#include "adapter/binance/instrument/InstrumentLoader.h"
#include "adapter/binance/instrument/Symbology.h"
#include "adapter/bybit/instrument/InstrumentLoader.h"
#include "adapter/bybit/instrument/Symbology.h"
#include "adapter/common/instrument/SavedInstrumentsError.h"
#include "adapter/okx/instrument/InstrumentLoader.h"
#include "adapter/okx/instrument/Symbology.h"
#include "model/domain/Currencies.h"
#include "model/instrument/InstrumentSpec.h"
#include "output/report/ConsoleReporter.h"
#include "output/report/ReportLevel.h"
#include "robot/backtest/BacktestInputs.h"
#include "robot/backtest/BacktestOptions.h"
#include "robot/backtest/BacktestRunner.h"
#include "robot/backtest/BacktestVenue.h"
#include "robot/backtest/InstrumentsError.h"
#include "robot/strategy/StrategyRegistry.h"
#include "scoof/strategy/BuiltinStrategies.h"
#include "store/columns/BookColumns.h"
#include "store/columns/FundingColumns.h"
#include "store/columns/LiquidationColumns.h"
#include "store/columns/TimeUnit.h"
#include "store/columns/TradeColumns.h"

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

    // The instrument backtested unless another is given: that of the recordings in data/, named
    // as Binance's adapter names it, so that its saved instruments list has it.
    constexpr std::string_view DEFAULT_INSTRUMENT = "SOLUSDT-LINEAR.BINANCE";

    // The columns of trades as data/ records them: the exchange's trade time in milliseconds,
    // the recorder's receive time in nanoseconds, prices and quantities as text, and
    // is_buyer_maker for the aggressor. Every row is taken as the instrument's, whatever
    // symbol it names: a file holds one instrument's trades.
    scoof::store::TradeColumns recorded_trades(const scoof::InstrumentSpec& spec) {
        scoof::store::TradeColumns columns;
        columns.instrument.id = spec.id();
        columns.time.ts_venue = "trade_time";
        columns.time.ts_local = "received_time";
        columns.time.ts_local_unit = scoof::store::TimeUnit::nanoseconds;
        columns.size = "quantity";
        columns.buyer_maker = "is_buyer_maker";
        columns.price_precision = spec.price_precision();
        columns.size_precision = spec.size_precision();
        return columns;
    }

    // The columns of order books as data/ records them, a level a row: a snapshot's rows first,
    // then those of each update, numbered by final_update_id, the exchange's time in
    // milliseconds, the recorder's receive time in nanoseconds, prices and quantities as text.
    scoof::store::BookColumns recorded_books(const scoof::InstrumentSpec& spec) {
        scoof::store::BookColumns columns;
        columns.instrument.id = spec.id();
        columns.time.ts_venue = "event_time";
        columns.time.ts_local = "received_time";
        columns.time.ts_local_unit = scoof::store::TimeUnit::nanoseconds;
        columns.size = "quantity";
        columns.kind = "event_type";
        columns.sequence = "final_update_id";
        columns.price_precision = spec.price_precision();
        columns.size_precision = spec.size_precision();
        return columns;
    }

    // The columns of funding rates as data/ records them, Binance's history of the rates
    // charged: funding_time, the time each was charged, in milliseconds, which is also when it
    // happened; funding_rate and mark_price as text, the mark price empty for older rates.
    scoof::store::FundingColumns recorded_funding(const scoof::InstrumentSpec& spec) {
        scoof::store::FundingColumns columns;
        columns.instrument.id = spec.id();
        columns.time.ts_venue = "funding_time";
        columns.time.ts_local.reset(); // none: each rate arrived when charged
        columns.rate = "funding_rate";
        columns.funding_time.reset(); // every rate is the one charged at its ts_venue
        columns.price_precision = spec.price_precision();
        return columns;
    }

    // Liquidations as scoof_collector writes them, data/ having none of its own: by their schema,
    // at the instrument's precisions.
    scoof::store::LiquidationColumns recorded_liquidations(const scoof::InstrumentSpec& spec) {
        scoof::store::LiquidationColumns columns;
        columns.price_precision = spec.price_precision();
        columns.size_precision = spec.size_precision();
        return columns;
    }

    // Binance lists every contract in one response, so its saved list is one file.
    [[nodiscard]]
    std::expected<void, InstrumentsError> read_binance(const InstrumentId& instrument, const Responses responses, Instruments& instruments) {
        if (!scoof::adapter::binance::binance_symbol(instrument)) {
            return std::unexpected(
                InstrumentsError{InstrumentsErrc::invalid_instrument, std::format("{} is no Binance instrument id, as BTCUSDT-LINEAR.BINANCE", instrument.value())});
        }
        if (responses.size() != 1) {
            return std::unexpected(InstrumentsError{InstrumentsErrc::invalid_response,
                                                    std::format("Binance's instruments are one response, of /fapi/v1/exchangeInfo, not {}", responses.size())});
        }
        scoof::Currencies currencies;
        scoof::adapter::binance::InstrumentLoader loader({}, instruments, currencies);
        return loader.read_saved(responses.front()).transform([](const auto&) {}).transform_error(not_a_list);
    }

    // Bybit's saved pages are read as of the category the instrument's id names.
    [[nodiscard]]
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
    [[nodiscard]]
    std::expected<void, InstrumentsError> read_okx(const InstrumentId& instrument, const Responses responses, Instruments& instruments) {
        if (!scoof::adapter::okx::inst_id(instrument)) {
            return std::unexpected(InstrumentsError{InstrumentsErrc::invalid_instrument, std::format("{} is no OKX instrument id, as BTC-USDT-SWAP.OKX", instrument.value())});
        }
        scoof::Currencies currencies;
        scoof::adapter::okx::InstrumentLoader loader({}, instruments, currencies);
        return loader.read_saved(responses).transform([](const auto&) {}).transform_error(not_a_list);
    }
}

int main(const int argc, char** argv) {
    // The strategies this program offers, and what it says when asked wrong.
    const scoof::robot::StrategyRegistry& strategies = scoof::strategies::builtin_strategies();
    const auto usage = [&] {
        return std::format("usage: scoof_backtest [options]\n{}\n  the files are laid out as data/ records them: trades (trade_time, received_time, price, quantity,\n"
                           "  is_buyer_maker, trade_id) and order books (event_time, received_time, event_type, final_update_id,\n"
                           "  side, price, quantity) and funding rates (funding_time, funding_rate, mark_price); liquidations as\n"
                           "  scoof_collector writes them; {} is traded\n"
                           "  unless another instrument is given\n"
                           "  saved instruments are read of Binance, Bybit and OKX, e.g.\n"
                           "         curl 'https://fapi.binance.com/fapi/v1/exchangeInfo' > usdm.json\n"
                           "         curl 'https://api.bybit.com/v5/market/instruments-info?category=linear&limit=1000' > linear.json\n"
                           "         curl 'https://www.okx.com/api/v5/public/instruments?instType=SWAP' > swap.json\n"
                           "  strategy files: scoof/config/ has one of each strategy, as\n"
                           "          {{\"strategy\": \"emacross\", \"params\": {{\"qty\": 0.001, \"fast\": 9, \"slow\": 21}}}}\n{}",
                           scoof::robot::BACKTEST_USAGE, DEFAULT_INSTRUMENT, strategies.usage());
    };
    const std::vector<std::string_view> args(argv + 1, argv + argc);
    const auto options = scoof::robot::parse_backtest_options(args);
    if (!options) {
        std::println(stderr, "error: {}\n{}", options.error().detail, usage());
        return 2;
    }
    if (options->help) {
        std::println("{}", usage());
        return 0;
    }
    // The venues whose saved instruments this program reads: the only place that knows them.
    const std::array venues{
        scoof::robot::BacktestVenue{.venue = "BINANCE", .read = read_binance},
        scoof::robot::BacktestVenue{.venue = "BYBIT", .read = read_bybit},
        scoof::robot::BacktestVenue{.venue = "OKX", .read = read_okx},
    };
    const scoof::robot::BacktestInputs inputs{.default_instrument = DEFAULT_INSTRUMENT, .trade_columns = recorded_trades, .book_columns = recorded_books,
                                                  .funding_columns = recorded_funding, .liquidation_columns = recorded_liquidations, .venues = venues};
    // What the backtest and its strategy say goes to the console: every bar only with --verbose.
    scoof::output::ConsoleReporter reporter(options->verbose ? scoof::output::ReportLevel::detail : scoof::output::ReportLevel::info);
    return scoof::robot::run_backtest(*options, inputs, reporter, strategies);
}
