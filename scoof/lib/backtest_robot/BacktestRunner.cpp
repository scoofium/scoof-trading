#include "BacktestRunner.h"

#include <algorithm>
#include <chrono>
#include <format>
#include <fstream>
#include <iterator>
#include <memory>
#include <optional>
#include <print>
#include <string_view>
#include <utility>
#include <vector>

#include "bar/Bar.h"
#include "common/DecimalText.h"
#include "domain/Currency.h"
#include "domain/Money.h"
#include "instrument/CryptoPerpetual.h"
#include "instrument/InstrumentSpec.h"
#include "sim/backtest/Backtest.h"
#include "sim/backtest/SimVenue.h"
#include "sim/data/DataSource.h"
#include "sim/data/ReaderSource.h"
#include "store/TradeReader.h"
#include "store/columns/TimeUnit.h"
#include "store/columns/TradeColumns.h"
#include "tick/QuoteTick.h"
#include "tick/TradeTick.h"

namespace scoof::robot {
    namespace {
        using Backtest = sim::Backtest<QuoteTick, TradeTick, Bar>;
        using SimVenue = sim::SimVenue<QuoteTick, TradeTick, Bar>;
        using TradeSource = sim::ReaderSource<store::TradeReader, QuoteTick, TradeTick, Bar>;

        // Currencies are kept to hundred-millionths, as the venues' are.
        constexpr FixedPrecision CURRENCY_PRECISION = 8;

        // The columns of trades as data/ records them: the exchange's trade time in
        // milliseconds, the recorder's receive time in nanoseconds, prices and quantities as
        // text, and is_buyer_maker for the aggressor. Every row is taken as `instrument`'s,
        // whatever symbol it names: a file holds one instrument's trades.
        store::TradeColumns recorded_trades(const InstrumentSpec& spec) {
            store::TradeColumns columns;
            columns.instrument.id = spec.id();
            columns.time.ts_event = "trade_time";
            columns.time.ts_init = "received_time";
            columns.time.ts_init_unit = store::TimeUnit::nanoseconds;
            columns.size = "quantity";
            columns.buyer_maker = "is_buyer_maker";
            columns.price_precision = spec.price_precision();
            columns.size_precision = spec.size_precision();
            return columns;
        }

        // What the symbol has before `quote`, as "SOL" of "SOLUSDT-PERP" and "BTC" of
        // "BTC-USDT-SWAP"; empty if it does not hold the quote currency, or starts with it.
        std::string_view base_of(const std::string_view symbol, const std::string_view quote) {
            const std::size_t at = symbol.find(quote);
            if (at == std::string_view::npos) {
                return {};
            }
            std::string_view base = symbol.substr(0, at);
            while (!base.empty() && (base.back() == '-' || base.back() == '_')) {
                base.remove_suffix(1);
            }
            return base;
        }

        // The whole of the file at `path`; nothing if it cannot be read.
        std::optional<std::string> contents_of(const std::string& path) {
            std::ifstream file(path, std::ios::binary);
            if (!file) {
                return std::nullopt;
            }
            std::string contents{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
            return file.bad() ? std::nullopt : std::optional(std::move(contents));
        }

        // The instruments the options ask for: the venue's own, of the files saved, or one made.
        std::expected<Instruments, InstrumentsError> instruments_of(const TradingPlan& plan, const BacktestOptions& options, const std::span<const BacktestVenue> venues) {
            if (options.instruments.empty()) {
                return backtest_instruments(plan, options);
            }
            std::vector<std::string> bodies;
            for (const std::string& path: options.instruments) {
                auto body = contents_of(path);
                if (!body) {
                    return std::unexpected(InstrumentsError{InstrumentsErrc::unreadable_file, std::format("{} cannot be read", path)});
                }
                bodies.push_back(std::move(*body));
            }
            const std::vector<std::string_view> responses(bodies.begin(), bodies.end());
            return saved_instruments(plan, responses, venues);
        }

        std::string timestamp(const std::chrono::milliseconds time) {
            return std::format("{:%F %T}", std::chrono::floor<std::chrono::seconds>(std::chrono::sys_time<std::chrono::milliseconds>(time)));
        }

        void print(const sim::BacktestResult& result, const TradingPlan& plan) {
            std::println("backtest of {}: {} trades replayed, {} to {}", plan.instrument.value(), result.items, timestamp(result.start), timestamp(result.end));
            std::println("orders: {} submitted, {} fills", result.execution.orders, result.fills.size());
            if (result.risk) {
                std::println("risk: {} checked, {} denied", result.risk->checked, result.risk->denied);
            }
            for (const Position& position: result.positions) {
                std::println("position {}: {} {}, realized {}", position.instrument_id().value(),
                             position.side() == PositionSide::Long ? "long" : position.side() == PositionSide::Short ? "short" : "flat", position.quantity(),
                             position.realized_pnl());
            }
            for (const sim::VenueResult& venue: result.venues) {
                std::println("{}: {} orders, {} rejected, {} fills", venue.venue, venue.stats.orders, venue.stats.rejected, venue.stats.fills);
                for (const auto& [currency, balance]: venue.balances) {
                    const auto drawdown = venue.max_drawdowns.find(currency);
                    std::println("  {} {} after fees, max drawdown {}", balance, currency, drawdown != venue.max_drawdowns.end() ? std::format("{}", drawdown->second) : "none");
                }
            }
        }
    }

    std::expected<Instruments, InstrumentsError> backtest_instruments(const TradingPlan& plan, const BacktestOptions& options) {
        const std::string_view base_symbol = options.base ? std::string_view(*options.base) : base_of(plan.instrument.symbol(), options.quote);
        const auto base = Currency::from(CURRENCY_PRECISION, base_symbol);
        const auto quote = Currency::from(CURRENCY_PRECISION, options.quote);
        if (!quote) {
            return std::unexpected(InstrumentsError{InstrumentsErrc::invalid_currency, std::format("{} is no currency", options.quote)});
        }
        if (base_symbol.empty() || !base) {
            return std::unexpected(InstrumentsError{InstrumentsErrc::invalid_currency, std::format("{} does not tell its base currency before {}: give it with --base", plan.instrument.value(), options.quote)});
        }
        if (options.price_precision > CURRENCY_PRECISION || options.size_precision > CURRENCY_PRECISION) {
            return std::unexpected(InstrumentsError{InstrumentsErrc::invalid_precision,
                                                    std::format("precisions of {} and {} decimals: {} at most", options.price_precision, options.size_precision, CURRENCY_PRECISION)});
        }
        const Quantity<> step(1, static_cast<FixedPrecision>(options.size_precision));
        const auto spec = InstrumentSpec::from(plan.instrument, Price<>(1, static_cast<FixedPrecision>(options.price_precision)), step, step);
        const auto perpetual = spec ? CryptoPerpetual::from(*spec, *base, *quote, *quote, false) : std::nullopt;
        if (!perpetual) {
            return std::unexpected(InstrumentsError{InstrumentsErrc::invalid_instrument,
                                                    std::format("{} cannot be a perpetual of {} against {} at those precisions", plan.instrument.value(), base_symbol, options.quote)});
        }
        Instruments instruments;
        instruments.add(Instrument(*perpetual));
        return instruments;
    }

    std::expected<Instruments, InstrumentsError> saved_instruments(const TradingPlan& plan, const std::span<const std::string_view> responses,
                                                                   const std::span<const BacktestVenue> venues) {
        const auto venue = std::ranges::find(venues, plan.instrument.venue(), &BacktestVenue::venue);
        if (venue == venues.end()) {
            return std::unexpected(InstrumentsError{InstrumentsErrc::unknown_venue, std::format("the saved instruments of {} cannot be read here: no such venue", plan.instrument.venue())});
        }
        Instruments instruments;
        if (const auto read = venue->read(plan.instrument, responses, instruments); !read) {
            return std::unexpected(InstrumentsError{read.error().errc, std::format("the saved instruments of {}: {}", venue->venue, read.error().detail)});
        }
        if (instruments.find(plan.instrument) == nullptr) {
            return std::unexpected(InstrumentsError{InstrumentsErrc::not_listed, std::format("{} is not among the saved instruments of {}: is it trading, and its list the one saved?",
                                                                                  plan.instrument.value(), venue->venue)});
        }
        return instruments;
    }

    int run_backtest(const BacktestOptions& options, const std::span<const BacktestVenue> venues) {
        const auto plan = plan_of(options.strategy, BACKTEST_INSTRUMENT);
        if (!plan) {
            std::println(stderr, "error: {}", plan.error().detail);
            return 2;
        }
        auto instruments = instruments_of(*plan, options, venues);
        if (!instruments) {
            std::println(stderr, "error: {}", instruments.error().detail);
            return 2;
        }
        const Instrument& instrument = *instruments->find(plan->instrument);
        const InstrumentSpec spec = spec_of(instrument);
        const Currency settlement = sim::settlement_of(instrument);
        std::println("{}: prices at {}, sizes at {}, at least {}, settled in {}; {}", plan->instrument.value(), spec.price_increment(), spec.size_increment(),
                     spec.min_quantity(), settlement.symbol(), options.instruments.empty() ? "made of the options" : "as its venue lists it");
        const auto deposit = protocol::parse_decimal(options.deposit);
        if (!deposit || deposit->raw() < 0) {
            std::println(stderr, "error: {} is no amount to deposit", options.deposit);
            return 2;
        }

        Backtest backtest(std::move(*instruments), {.risk = risk_limits(*plan)});
        SimVenue venue(backtest, plan->instrument.venue(),
                       {.latency = options.latency,
                        .matching = {.slippage_ticks = options.slippage_ticks},
                        .fees = {.maker_ppm = options.maker_fee_ppm, .taker_ppm = options.taker_fee_ppm},
                        .deposits = {{.currency = settlement, .amount = Money<>(deposit->raw(), deposit->precision())}}});

        // The backtest merges the files by time, so they may be given in any order.
        std::vector<const TradeSource*> sources;
        for (const std::string& path: options.trades) {
            auto reader = store::TradeReader::open(path, recorded_trades(spec));
            if (!reader) {
                std::println(stderr, "error: {}: {}", path, reader.error().detail);
                return 2;
            }
            auto source = std::make_unique<TradeSource>(std::move(*reader));
            sources.push_back(source.get());
            backtest.add_data(std::move(source));
        }

        if (const auto ready = set_up(backtest.node(), venue, *plan); !ready) {
            std::println(stderr, "error: {}", ready.error().detail);
            return 2;
        }

        const sim::BacktestResult result = backtest.run();
        print(result, *plan);

        // The backtest ends for a file where its reader stopped, so whether each was read
        // through is the reader's to say.
        int code = 0;
        for (std::size_t i = 0; i < sources.size(); ++i) {
            if (const auto& error = sources[i]->reader().error()) {
                std::println(stderr, "error: {} stopped after {} trades: {}", options.trades[i], sources[i]->reader().count(), error->detail);
                code = 1;
            }
        }
        return code;
    }
}
