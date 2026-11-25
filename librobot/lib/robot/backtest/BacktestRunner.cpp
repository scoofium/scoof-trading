#include "robot/backtest/BacktestRunner.h"

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <format>
#include <fstream>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

#include "model/bar/Bar.h"
#include "model/book/OrderBookDeltas.h"
#include "model/domain/Currency.h"
#include "model/domain/Money.h"
#include "model/funding/FundingRate.h"
#include "model/instrument/CryptoPerpetual.h"
#include "model/instrument/InstrumentSpec.h"
#include "model/position/PositionSide.h"
#include "model/tick/QuoteTick.h"
#include "model/tick/TradeTick.h"
#include "tools/decimal/DecimalText.h"
#include "tools/decimal/FixedCast.h"
#include "sim/backtest/Backtest.h"
#include "sim/backtest/EquityStats.h"
#include "sim/backtest/ResultFiles.h"
#include "sim/backtest/RoundTrip.h"
#include "sim/backtest/SimVenue.h"
#include "sim/backtest/TradeStats.h"
#include "sim/data/BookQuoteSource.h"
#include "sim/data/BookQuoteStats.h"
#include "sim/data/DataSource.h"
#include "sim/data/ReadProgress.h"
#include "sim/data/ReaderSource.h"
#include "sim/data/TrackedReader.h"
#include "store/reader/BookReader.h"
#include "store/reader/FundingReader.h"
#include "store/reader/LiquidationReader.h"
#include "store/reader/QuoteReader.h"
#include "store/StoreError.h"
#include "store/reader/TradeReader.h"
#include "store/columns/BookColumns.h"
#include "store/columns/FundingColumns.h"
#include "store/columns/LiquidationColumns.h"
#include "store/columns/QuoteColumns.h"
#include "store/columns/TradeColumns.h"
#include "store/reader/ChainedReader.h"
#include "store/recording/RecordedData.h"
#include "store/recording/RecordingFiles.h"
#include "store/recording/RecordingLayout.h"

namespace scoof::robot {
    namespace {
        // How far each file was read: the same for every reader of the store.
        using FileRead = sim::ReadProgress<store::StoreError>;

        // Files of one kind read as one, a period after another, written down how far.
        template<typename Reader, typename Columns>
        using Files = sim::TrackedReader<store::ChainedReader<Reader, Columns>>;

        // libsim's sources of the files, of the robot's market data (RobotTypes).
        using TradeFile = RobotTypes::apply_after<sim::ReaderSource, Files<store::TradeReader, store::TradeColumns>>;
        using QuoteFile = RobotTypes::apply_after<sim::ReaderSource, Files<store::QuoteReader, store::QuoteColumns>>;
        using BookFile = RobotTypes::apply_after<sim::BookQuoteSource, Files<store::BookReader, store::BookColumns>>;
        using FundingFile = RobotTypes::apply_after<sim::ReaderSource, Files<store::FundingReader, store::FundingColumns>>;
        using LiquidationFile = RobotTypes::apply_after<sim::ReaderSource, Files<store::LiquidationReader, store::LiquidationColumns>>;

        // What is replayed of one kind: a file given, or a recording's files of the kind, read
        // as one; how far it was read is kept here, as its source goes with the backtest.
        struct Replayed final {
            store::RecordedData data = store::RecordedData::Trades;
            std::vector<std::filesystem::path> paths{};
            std::string name{}; // for the user: the file, or the recording's files of the kind
            FileRead read{};
            sim::BookQuoteStats book{}; // of books
        };

        // What the items of `data` are called.
        std::string_view items_of(const store::RecordedData data) {
            switch (data) {
                case store::RecordedData::Trades:       return "trades";
                case store::RecordedData::Quotes:       return "quotes";
                case store::RecordedData::Book:         return "book updates";
                case store::RecordedData::Funding:      return "funding rates";
                case store::RecordedData::Liquidations: return "liquidations";
            }
            return "items";
        }

        // How the collector writes liquidations: by their schema, at the instrument's precisions.
        store::LiquidationColumns recorded_liquidations(const InstrumentSpec& spec) {
            store::LiquidationColumns columns;
            columns.price_precision = spec.price_precision();
            columns.size_precision = spec.size_precision();
            return columns;
        }

        // How the collector's files are laid out: as libstore writes the types, by their schemas,
        // at the instrument's precisions.
        BacktestInputs recorded_layout() {
            BacktestInputs layout;
            layout.trade_columns = [](const InstrumentSpec& spec) {
                store::TradeColumns columns;
                columns.price_precision = spec.price_precision();
                columns.size_precision = spec.size_precision();
                return columns;
            };
            layout.quote_columns = [](const InstrumentSpec& spec) {
                store::QuoteColumns columns;
                columns.price_precision = spec.price_precision();
                columns.size_precision = spec.size_precision();
                return columns;
            };
            layout.book_columns = [](const InstrumentSpec& spec) {
                store::BookColumns columns;
                columns.price_precision = spec.price_precision();
                columns.size_precision = spec.size_precision();
                return columns;
            };
            layout.funding_columns = [](const InstrumentSpec& spec) {
                store::FundingColumns columns;
                columns.price_precision = spec.price_precision();
                return columns;
            };
            layout.liquidation_columns = recorded_liquidations;
            return layout;
        }

        // A source of `files`, read as `columns` say, or why it cannot be opened.
        template<typename Source, typename Reader, typename Columns, typename... Stats>
        [[nodiscard]]
        std::expected<std::unique_ptr<BacktestData>, store::StoreError> source_of(Replayed& files, Columns columns, Stats&... stats) {
            auto reader = store::ChainedReader<Reader, Columns>::open(files.paths, std::move(columns));
            if (!reader) {
                return std::unexpected(std::move(reader.error()));
            }
            return std::make_unique<Source>(Files<Reader, Columns>(std::move(*reader), files.read), stats...);
        }

        // Currencies are kept to hundred-millionths, as the venues' are.
        constexpr FixedPrecision CURRENCY_PRECISION = 8;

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
        [[nodiscard]]
        std::optional<std::string> contents_of(const std::filesystem::path& path) {
            std::ifstream file(path, std::ios::binary);
            if (!file) {
                return std::nullopt;
            }
            std::string contents{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
            return file.bad() ? std::nullopt : std::optional(std::move(contents));
        }

        // The instruments the options ask for: the venue's own, of `saved`, its instruments
        // request's responses saved, or else one made of the options.
        [[nodiscard]]
        std::expected<Instruments, InstrumentsError> instruments_of(const InstrumentId& instrument, const BacktestOptions& options, const std::span<const std::filesystem::path> saved,
                                                                    const std::span<const BacktestVenue> venues) {
            if (saved.empty()) {
                return backtest_instruments(instrument, options);
            }
            std::vector<std::string> bodies;
            for (const std::filesystem::path& path: saved) {
                auto body = contents_of(path);
                if (!body) {
                    return std::unexpected(InstrumentsError{InstrumentsErrc::unreadable_file, std::format("{} cannot be read", path.string())});
                }
                bodies.push_back(std::move(*body));
            }
            const std::vector<std::string_view> responses(bodies.begin(), bodies.end());
            return saved_instruments(instrument, responses, venues);
        }

        // The day `day` starts, as the recording's periods are told.
        std::chrono::sys_time<std::chrono::minutes> start_of(const std::chrono::sys_days day) {
            return std::chrono::sys_time<std::chrono::minutes>(day);
        }

        // The plan's instruments, named for the user.
        std::string traded(const TradingPlan& plan) {
            std::string out;
            for (const InstrumentId& instrument: plan.instruments) {
                out += out.empty() ? "" : ", ";
                out += instrument.value();
            }
            return out.empty() ? "no instrument" : out;
        }

        // Why the risk engine denied what it did, each reason with how often, the most first:
        // ": 12 submit rate, 3 position limit"; empty if it denied nothing.
        std::string denials_of(const RiskStats& stats) {
            std::vector<std::size_t> reasons;
            for (std::size_t reason = 0; reason < stats.by_reason.size(); ++reason) {
                if (stats.by_reason[reason] != 0) {
                    reasons.push_back(reason);
                }
            }
            std::ranges::stable_sort(reasons, std::greater{}, [&](const std::size_t reason) { return stats.by_reason[reason]; });
            std::string out;
            for (const std::size_t reason: reasons) {
                out += std::format("{} {} {}", out.empty() ? ":" : ",", stats.by_reason[reason], to_string(static_cast<RiskDenial>(reason)));
            }
            return out;
        }

        std::string timestamp(const std::chrono::milliseconds time) {
            return std::format("{:%F %T}", std::chrono::floor<std::chrono::seconds>(std::chrono::sys_time<std::chrono::milliseconds>(time)));
        }
    }

    std::expected<Instruments, InstrumentsError> backtest_instruments(const InstrumentId& instrument, const BacktestOptions& options) {
        const std::string_view base_symbol = options.base ? std::string_view(*options.base) : base_of(instrument.symbol(), options.quote);
        const auto base = Currency::from(CURRENCY_PRECISION, base_symbol);
        const auto quote = Currency::from(CURRENCY_PRECISION, options.quote);
        if (!quote) {
            return std::unexpected(InstrumentsError{InstrumentsErrc::invalid_currency, std::format("{} is no currency", options.quote)});
        }
        if (base_symbol.empty() || !base) {
            return std::unexpected(InstrumentsError{InstrumentsErrc::invalid_currency, std::format("{} does not tell its base currency before {}: give it with --base", instrument.value(), options.quote)});
        }
        if (options.price_precision > CURRENCY_PRECISION || options.size_precision > CURRENCY_PRECISION) {
            return std::unexpected(InstrumentsError{InstrumentsErrc::invalid_precision,
                                                    std::format("precisions of {} and {} decimals: {} at most", options.price_precision, options.size_precision, CURRENCY_PRECISION)});
        }
        const Quantity step(1, static_cast<FixedPrecision>(options.size_precision));
        const auto spec = InstrumentSpec::from(instrument, Price(1, static_cast<FixedPrecision>(options.price_precision)), step, step);
        const auto perpetual = spec ? CryptoPerpetual::from(*spec, *base, *quote, *quote) : std::nullopt;
        if (!perpetual) {
            return std::unexpected(InstrumentsError{InstrumentsErrc::invalid_instrument,
                                                    std::format("{} cannot be a perpetual of {} against {} at those precisions", instrument.value(), base_symbol, options.quote)});
        }
        Instruments instruments;
        instruments.add(Instrument(*perpetual));
        return instruments;
    }

    std::expected<Instruments, InstrumentsError> saved_instruments(const InstrumentId& instrument, const std::span<const std::string_view> responses,
                                                                   const std::span<const BacktestVenue> venues) {
        const auto venue = std::ranges::find(venues, instrument.venue(), &BacktestVenue::venue);
        if (venue == venues.end()) {
            return std::unexpected(InstrumentsError{InstrumentsErrc::unknown_venue, std::format("the saved instruments of {} cannot be read here: no such venue", instrument.venue())});
        }
        Instruments instruments;
        if (const auto read = venue->read(instrument, responses, instruments); !read) {
            return std::unexpected(InstrumentsError{read.error().errc, std::format("the saved instruments of {}: {}", venue->venue, read.error().detail)});
        }
        if (instruments.find(instrument) == nullptr) {
            return std::unexpected(InstrumentsError{InstrumentsErrc::not_listed, std::format("{} is not among the saved instruments of {}: is it trading, and its list the one saved?",
                                                                                  instrument.value(), venue->venue)});
        }
        return instruments;
    }

    std::expected<sim::BacktestResult, VenueError> run_plan(const TradingPlan& plan, Instruments instruments, sim::SimulatedExchangeConfig terms,
                                                            std::vector<std::unique_ptr<BacktestData>> data, output::Reporter& reporter) {
        if (plan.instruments.empty()) {
            return std::unexpected(VenueError{VenueErrc::unknown_instrument, "the strategy trades no instrument, so there is no venue to simulate"});
        }
        if (plan.venue_bars) {
            return std::unexpected(VenueError{VenueErrc::unsupported, "the strategy asks for the venue's bars, which a backtest has not: only those built from the trades"});
        }
        // One venue, the first instrument's: an instrument of another is refused when attached.
        Backtest backtest(std::move(instruments), {.risk = plan.risk});
        SimVenue venue(backtest, plan.instruments.front().venue(), std::move(terms));
        for (auto& source: data) {
            backtest.add_data(std::move(source));
        }
        if (const auto ready = set_up(backtest.node(), venue, plan, reporter); !ready) {
            return std::unexpected(ready.error());
        }
        return backtest.run();
    }

    void report(const sim::BacktestResult& result, const TradingPlan& plan, output::Reporter& reporter) {
        reporter.info("backtest of {}: {} items replayed, {} to {}", traded(plan), result.items, timestamp(result.start), timestamp(result.end));
        reporter.info("orders: {} submitted, {} fills", result.execution.orders, result.fills.size());
        if (result.risk) {
            reporter.info("risk: {} checked, {} denied{}", result.risk->checked, result.risk->denied, denials_of(*result.risk));
        }
        for (const Position& position: result.positions) {
            reporter.info("position {}: {} {}, realized {}", position.instrument_id().value(), to_string(position.side()), position.quantity(),
                          position.realized_pnl());
        }
        const sim::TradeStats trades = sim::trade_stats(result.trades);
        if (trades.closed != 0) {
            const auto factor = trades.profit_factor();
            reporter.info("trades: {} closed, {} won and {} lost ({:.0f}% won), net {:.8g} after {:.8g} of commissions", trades.closed, trades.won, trades.lost,
                          100.0 * trades.win_rate(), trades.net, trades.commissions);
            reporter.info("  average win {:.8g}, average loss {:.8g}, profit factor {}, best {:.8g}, worst {:.8g}, held {} on average", trades.average_win(),
                          trades.average_loss(), factor ? std::format("{:.2f}", *factor) : "none: nothing lost", trades.best, trades.worst,
                          std::chrono::duration_cast<std::chrono::seconds>(trades.held));
        } else {
            reporter.info("trades: none closed");
        }
        if (trades.open != 0) {
            reporter.info("  {} still open at the end, not counted", trades.open);
        }
        for (std::size_t i = 0; i < result.trades.size(); ++i) {
            const sim::RoundTrip& trade = result.trades[i];
            const auto net = trade.net();
            reporter.detail("  #{} {} {} {}  {} to {}  in at {:.8g}, out at {:.8g}  net {}{}", i + 1, to_string(trade.side), trade.quantity,
                            trade.instrument.value(), timestamp(trade.opened), timestamp(trade.closed), trade.entry_price, trade.exit_price,
                            net ? std::format("{}", *net) : "out of range", trade.open ? ", still open" : "");
        }
        for (const sim::VenueResult& venue: result.venues) {
            reporter.info("{}: {} orders, {} rejected, {} fills", venue.venue, venue.stats.orders, venue.stats.rejected, venue.stats.fills);
            for (const auto& [currency, balance]: venue.balances) {
                const auto drawdown = venue.max_drawdowns.find(currency);
                reporter.info("  {} {} after fees, max drawdown {}", balance, currency, drawdown != venue.max_drawdowns.end() ? std::format("{}", drawdown->second) : "none");
            }
            // Funding is in the balances already; told apart, as it is neither profit nor fees.
            for (const auto& [currency, funding]: venue.funding) {
                reporter.info("  {} {} of funding received, {} payments", funding, currency, venue.stats.funding_payments);
            }
            if (venue.stats.funding_unpriced != 0) {
                reporter.info("  {} funding times passed uncharged, with no price to value the position at", venue.stats.funding_unpriced);
            }
            // Of the account's worth, open positions counted: the balance moves only as they close.
            for (const sim::EquityStats& equity: sim::equity_stats(venue.equity)) {
                reporter.info("  equity in {}: {} to {}, low {}, high {}, max drawdown {}, over {} points", equity.currency, equity.first, equity.last, equity.low,
                              equity.high, equity.max_drawdown, equity.points);
            }
        }
    }

    int run_backtest(const BacktestOptions& options, const BacktestInputs& inputs, output::Reporter& reporter, const StrategyRegistry& strategies) {
        // A recording is of the instrument its directory is named for, the one traded unless the
        // strategy names another, which the recording cannot be of.
        std::optional<InstrumentId> recorded;
        if (options.data) {
            recorded = store::recording_instrument(*options.data);
            if (!recorded) {
                reporter.error("error: {} is no recording: its directory is named for its instrument's id, as BTCUSDT-LINEAR.BYBIT", *options.data);
                return 2;
            }
        }
        const auto plan = plan_of(options.strategy, recorded ? recorded->value() : inputs.default_instrument, strategies);
        if (!plan) {
            reporter.error("error: {}", plan.error().detail);
            return 2;
        }
        // The files are one instrument's trades, so one is all a backtest of them can trade.
        if (plan->instruments.size() != 1) {
            reporter.error("error: the files of trades are one instrument's, and the strategy {} trades {}", plan->strategy->name, traded(*plan));
            return 2;
        }
        const InstrumentId& traded_instrument = plan->instruments.front();
        if (recorded && *recorded != traded_instrument) {
            reporter.error("error: {} is a recording of {}, and the strategy {} trades {}", *options.data, recorded->value(), plan->strategy->name, traded_instrument.value());
            return 2;
        }

        // What is replayed, in the order it is added to the backtest, which merges it by time:
        // of items of one time, the trades' come first, being added first. A book's update of a
        // trade's time may show the trade already or not, which the file does not say: after the
        // trade, it leaves a resting order where the trade put it in its queue either way, while
        // before it, showing it, the trade would move the order up a second time. Quotes go with
        // the books. Funding rates come last, charged on the position as what happened at their
        // time left it.
        std::vector<Replayed> replayed;
        std::vector<std::filesystem::path> saved(options.instruments.begin(), options.instruments.end());
        std::string listed = options.instruments.empty() ? "made of the options" : "as its venue lists it";
        if (options.data) {
            const store::RecordingRange range{
                .from = options.from ? std::optional(start_of(*options.from)) : std::nullopt,
                .until = options.to ? std::optional(start_of(*options.to + std::chrono::days(1))) : std::nullopt,
            };
            auto files = store::find_recording(*options.data, *recorded, range);
            if (!files) {
                reporter.error("error: {}", files.error().detail);
                return 2;
            }
            const std::string days = options.from || options.to
                                         ? std::format(" from {} to {}", options.from ? std::format("{:%F}", *options.from) : "its start", options.to ? std::format("{:%F}", *options.to) : "its end")
                                         : "";
            if (files->empty()) {
                reporter.error("error: {} has no recording of {}{}", *options.data, recorded->value(), days);
                return 2;
            }
            reporter.info("{}: {} files of trades, {} of order books, {} of quotes, {} of funding rates, {} of liquidations{}", *options.data, files->trades.size(),
                          files->books.size(), files->quotes.size(), files->funding.size(), files->liquidations.size(), days);
            if (!files->incomplete.empty()) {
                reporter.info("  {} files left out, still a .part: being recorded, or cut short, as {}", files->incomplete.size(), files->incomplete.front().string());
            }
            for (const store::RecordedData data: {store::RecordedData::Trades, store::RecordedData::Book, store::RecordedData::Quotes, store::RecordedData::Funding,
                                                  store::RecordedData::Liquidations}) {
                const auto& paths = files->of(data);
                if (paths.empty()) {
                    continue;
                }
                if (data == store::RecordedData::Quotes && !files->books.empty()) {
                    reporter.info("  its quotes are not replayed: those of its order books are");
                    continue;
                }
                const std::string name = paths.size() == 1 ? paths.front().string()
                                                           : std::format("{} ({} files)", (std::filesystem::path(*options.data) / store::recording_name(*recorded, data)).string() + "_*", paths.size());
                replayed.push_back(Replayed{.data = data, .paths = paths, .name = name});
            }
            if (saved.empty() && !files->instruments.empty()) {
                if (!options.makes_instrument.empty()) {
                    reporter.error("error: {} makes an instrument, but the recording has the venue's own saved: leave it out, or give --instruments", options.makes_instrument);
                    return 2;
                }
                saved = std::move(files->instruments);
                listed = files->instruments_saved ? std::format("as its venue listed it on {:%F %H:%M}", *files->instruments_saved) : "as its venue listed it when recorded";
            }
        } else {
            const auto add = [&](const store::RecordedData data, const std::vector<std::string>& paths) {
                for (const std::string& path: paths) {
                    replayed.push_back(Replayed{.data = data, .paths = {path}, .name = path});
                }
            };
            add(store::RecordedData::Trades, options.trades);
            add(store::RecordedData::Book, options.books);
            add(store::RecordedData::Quotes, options.quotes);
            add(store::RecordedData::Funding, options.funding);
            add(store::RecordedData::Liquidations, options.liquidations);
        }
        // The files given are laid out as the program says; a recording's as the collector wrote them.
        const BacktestInputs collector_files = recorded_layout();
        const BacktestInputs& layout = options.data ? collector_files : inputs;
        const auto has = [&](const store::RecordedData data) {
            return std::ranges::any_of(replayed, [&](const Replayed& files) { return files.data == data; });
        };
        for (const store::RecordedData data: {store::RecordedData::Trades, store::RecordedData::Quotes, store::RecordedData::Book, store::RecordedData::Funding,
                                              store::RecordedData::Liquidations}) {
            const bool known = data == store::RecordedData::Trades  ? bool(layout.trade_columns)
                             : data == store::RecordedData::Quotes  ? bool(layout.quote_columns)
                             : data == store::RecordedData::Book    ? bool(layout.book_columns)
                             : data == store::RecordedData::Funding ? bool(layout.funding_columns)
                                                                    : bool(layout.liquidation_columns);
            if (has(data) && !known) {
                reporter.error("error: the program does not say how its files of {} are laid out", items_of(data));
                return 2;
            }
        }

        auto instruments = instruments_of(traded_instrument, options, saved, inputs.venues);
        if (!instruments) {
            reporter.error("error: {}", instruments.error().detail);
            return 2;
        }
        const Instrument& instrument = *instruments->find(traded_instrument);
        const InstrumentSpec spec = spec_of(instrument);
        const Currency settlement = sim::settlement_of(instrument);
        reporter.info("{}: prices at {}, sizes at {}, at least {}, settled in {}; {}", traded_instrument.value(), spec.price_increment(), spec.size_increment(),
                      spec.min_quantity(), settlement.symbol(), listed);
        const auto deposit = parse_decimal(options.deposit);
        if (!deposit || deposit->raw() < 0) {
            reporter.error("error: {} is no amount to deposit", options.deposit);
            return 2;
        }

        std::vector<std::unique_ptr<BacktestData>> data;
        for (Replayed& files: replayed) {
            std::expected<std::unique_ptr<BacktestData>, store::StoreError> source;
            switch (files.data) {
                case store::RecordedData::Trades:
                    source = source_of<TradeFile, store::TradeReader>(files, layout.trade_columns(spec));
                    break;
                case store::RecordedData::Quotes:
                    source = source_of<QuoteFile, store::QuoteReader>(files, layout.quote_columns(spec));
                    break;
                case store::RecordedData::Book:
                    source = source_of<BookFile, store::BookReader>(files, layout.book_columns(spec), files.book);
                    break;
                case store::RecordedData::Funding:
                    source = source_of<FundingFile, store::FundingReader>(files, layout.funding_columns(spec));
                    break;
                case store::RecordedData::Liquidations:
                    source = source_of<LiquidationFile, store::LiquidationReader>(files, layout.liquidation_columns(spec));
                    break;
            }
            if (!source) {
                reporter.error("error: {}: {}", files.paths.front().string(), source.error().detail);
                return 2;
            }
            data.push_back(std::move(*source));
        }
        if (!has(store::RecordedData::Book) && !has(store::RecordedData::Quotes)) {
            reporter.info("no order books or quotes: market orders fill at the last trade's price, the spread not paid");
        }
        if (!has(store::RecordedData::Funding) && std::holds_alternative<CryptoPerpetual>(instrument)) {
            reporter.info("no funding rates: the position pays no funding");
        }

        sim::SimulatedExchangeConfig terms{.latency = options.latency,
                                           .matching = {.touch = options.touch, .slippage_ticks = options.slippage_ticks},
                                           .fees = {.maker_ppm = options.maker_fee_ppm, .taker_ppm = options.taker_fee_ppm},
                                           .deposits = {{.currency = settlement, .amount = fixed_cast<Money>(*deposit)}}};
        const auto result = run_plan(*plan, std::move(*instruments), std::move(terms), std::move(data), reporter);
        if (!result) {
            reporter.error("error: {}", result.error().detail);
            return 2;
        }
        report(*result, *plan, reporter);
        for (const Replayed& files: replayed) {
            if (files.data == store::RecordedData::Book) {
                const sim::BookQuoteStats& made = files.book;
                reporter.info("{}: {} book updates, {} quotes made of them{}{}", files.name, made.updates, made.quotes,
                              made.refused > 0 ? std::format(", {} updates out of turn", made.refused) : "",
                              made.crossed > 0 ? std::format(", {} crossed books", made.crossed) : "");
            } else if (files.data == store::RecordedData::Funding || files.data == store::RecordedData::Liquidations) {
                reporter.info("{}: {} {}", files.name, files.read.items, items_of(files.data));
            } else if (files.read.skipped != 0) {
                reporter.info("{}: {} {}, {} rows of no size left out", files.name, files.read.items, items_of(files.data), files.read.skipped);
            }
        }

        int code = 0;
        if (options.out) {
            if (const auto written = sim::write_results(*options.out, *result); !written) {
                reporter.error("error: {}", written.error().detail);
                code = 1;
            } else {
                reporter.info("{}: trades.csv of {} round trips, equity.csv", *options.out, result->trades.size());
            }
        }

        // The backtest ends for a file where its reader stopped, so whether each was read
        // through is the reader's to say.
        for (const Replayed& files: replayed) {
            if (files.read.error) {
                reporter.error("error: {} stopped after {} {}: {}", files.name, files.read.items, items_of(files.data), files.read.error->detail);
                code = 1;
            }
        }
        return code;
    }
}
