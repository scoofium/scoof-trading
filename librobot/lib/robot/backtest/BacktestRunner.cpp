#include "robot/backtest/BacktestRunner.h"

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <format>
#include <fstream>
#include <iterator>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

#include "model/bar/Bar.h"
#include "model/book/OrderBookDeltas.h"
#include "model/funding/FundingRate.h"
#include "model/domain/Currency.h"
#include "model/domain/Money.h"
#include "model/instrument/CryptoPerpetual.h"
#include "model/instrument/InstrumentSpec.h"
#include "model/tick/QuoteTick.h"
#include "model/tick/TradeTick.h"
#include "protocol/common/DecimalText.h"
#include "model/position/PositionSide.h"
#include "sim/backtest/RoundTrip.h"
#include "robot/backtest/TradeStats.h"
#include "robot/backtest/ResultFiles.h"
#include "robot/backtest/EquityStats.h"
#include "sim/backtest/Backtest.h"
#include "sim/backtest/SimVenue.h"
#include "sim/data/DataSource.h"
#include "sim/data/ReaderSource.h"
#include "sim/data/BookQuoteStats.h"
#include "sim/data/BookQuoteSource.h"
#include "store/BookReader.h"
#include "store/FundingReader.h"
#include "store/StoreError.h"
#include "store/TradeReader.h"
#include "store/columns/TradeColumns.h"

namespace scoof::robot {
    namespace {
        // How far a file was read: what its reader counted, and why it stopped early.
        struct FileRead final {
            std::uint64_t items = 0;
            std::uint64_t skipped = 0; // rows the reader left out, of those it can
            std::optional<store::StoreError> error{};
        };

        // A reader of a file that writes down in `read`, which must outlive it, how far it got:
        // a backtest keeps its sources, and they are gone with it.
        template<typename Reader>
        class Tracked final {
        public:
            Tracked(Reader reader, FileRead& read):
                _reader(std::move(reader)),
                _read(&read) {}

            [[nodiscard]]
            auto next() {
                auto item = _reader.next();
                _read->items = _reader.count();
                if constexpr (requires { _reader.skipped(); }) {
                    _read->skipped = _reader.skipped();
                }
                if (!item) {
                    _read->error = _reader.error();
                }
                return item;
            }

        private:
            Reader _reader;
            FileRead* _read;
        };

        // libsim's sources of the files, of the robot's market data; see robot/Robot.h for the list.
        using TradeFile = sim::ReaderSource<Tracked<store::TradeReader>, QuoteTick, TradeTick, Bar, OrderBookDeltas, FundingRate>;
        using BookFile = sim::BookQuoteSource<Tracked<store::BookReader>, QuoteTick, TradeTick, Bar, OrderBookDeltas, FundingRate>;
        using FundingFile = sim::ReaderSource<Tracked<store::FundingReader>, QuoteTick, TradeTick, Bar, OrderBookDeltas, FundingRate>;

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
        std::optional<std::string> contents_of(const std::string& path) {
            std::ifstream file(path, std::ios::binary);
            if (!file) {
                return std::nullopt;
            }
            std::string contents{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
            return file.bad() ? std::nullopt : std::optional(std::move(contents));
        }

        // The instruments the options ask for: the venue's own, of the files saved, or one made.
        std::expected<Instruments, InstrumentsError> instruments_of(const InstrumentId& instrument, const BacktestOptions& options, const std::span<const BacktestVenue> venues) {
            if (options.instruments.empty()) {
                return backtest_instruments(instrument, options);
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
            return saved_instruments(instrument, responses, venues);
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
        const Quantity<> step(1, static_cast<FixedPrecision>(options.size_precision));
        const auto spec = InstrumentSpec::from(instrument, Price<>(1, static_cast<FixedPrecision>(options.price_precision)), step, step);
        const auto perpetual = spec ? CryptoPerpetual::from(*spec, *base, *quote, *quote, false) : std::nullopt;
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
                                                            std::vector<std::unique_ptr<BacktestData>> data, Reporter& reporter) {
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

    void report(const sim::BacktestResult& result, const TradingPlan& plan, Reporter& reporter) {
        reporter.info("backtest of {}: {} items replayed, {} to {}", traded(plan), result.items, timestamp(result.start), timestamp(result.end));
        reporter.info("orders: {} submitted, {} fills", result.execution.orders, result.fills.size());
        if (result.risk) {
            reporter.info("risk: {} checked, {} denied{}", result.risk->checked, result.risk->denied, denials_of(*result.risk));
        }
        for (const Position& position: result.positions) {
            reporter.info("position {}: {} {}, realized {}", position.instrument_id().value(),
                          position.side() == PositionSide::Long ? "long" : position.side() == PositionSide::Short ? "short" : "flat", position.quantity(),
                          position.realized_pnl());
        }
        const TradeStats trades = trade_stats(result.trades);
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
            reporter.detail("  #{} {} {} {}  {} to {}  in at {:.8g}, out at {:.8g}  net {}{}", i + 1, trade.side == PositionSide::Long ? "long" : "short", trade.quantity,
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
            for (const EquityStats& equity: equity_stats(venue.equity)) {
                reporter.info("  equity in {}: {} to {}, low {}, high {}, max drawdown {}, over {} points", equity.currency, equity.first, equity.last, equity.low,
                              equity.high, equity.max_drawdown, equity.points);
            }
        }
    }

    int run_backtest(const BacktestOptions& options, const BacktestInputs& inputs, Reporter& reporter, const StrategyRegistry& strategies) {
        const auto plan = plan_of(options.strategy, inputs.default_instrument, strategies);
        if (!plan) {
            reporter.error("error: {}", plan.error().detail);
            return 2;
        }
        // The files are one instrument's trades, so one is all a backtest of them can trade.
        if (plan->instruments.size() != 1) {
            reporter.error("error: the files of trades are one instrument's, and the strategy {} trades {}", plan->strategy->name, traded(*plan));
            return 2;
        }
        const bool unknown_trades = !options.trades.empty() && !inputs.trade_columns;
        const bool unknown_books = !options.books.empty() && !inputs.book_columns;
        if (unknown_trades || unknown_books || (!options.funding.empty() && !inputs.funding_columns)) {
            reporter.error("error: the program does not say how its files of {} are laid out", unknown_trades ? "trades" : unknown_books ? "order books" : "funding rates");
            return 2;
        }
        const InstrumentId& traded_instrument = plan->instruments.front();
        auto instruments = instruments_of(traded_instrument, options, inputs.venues);
        if (!instruments) {
            reporter.error("error: {}", instruments.error().detail);
            return 2;
        }
        const Instrument& instrument = *instruments->find(traded_instrument);
        const InstrumentSpec spec = spec_of(instrument);
        const Currency settlement = sim::settlement_of(instrument);
        reporter.info("{}: prices at {}, sizes at {}, at least {}, settled in {}; {}", traded_instrument.value(), spec.price_increment(), spec.size_increment(),
                      spec.min_quantity(), settlement.symbol(), options.instruments.empty() ? "made of the options" : "as its venue lists it");
        const auto deposit = protocol::parse_decimal(options.deposit);
        if (!deposit || deposit->raw() < 0) {
            reporter.error("error: {} is no amount to deposit", options.deposit);
            return 2;
        }

        // The backtest merges the files by time, so they may be given in any order; of items
        // of one time, the trades' come first, being added first. A book's update of a trade's
        // time may show the trade already or not, which the file does not say: after the trade,
        // it leaves a resting order where the trade put it in its queue either way, while
        // before it, showing it, the trade would move the order up a second time. Funding rates
        // come last, charged on the position as what happened at their time left it. Each file
        // leaves here how far it was read: the books', then the trades', then the funding's.
        std::vector<std::string> paths;
        paths.insert(paths.end(), options.books.begin(), options.books.end());
        paths.insert(paths.end(), options.trades.begin(), options.trades.end());
        paths.insert(paths.end(), options.funding.begin(), options.funding.end());
        const std::size_t trades_from = options.books.size();
        const std::size_t funding_from = trades_from + options.trades.size();
        const auto items_of = [&](const std::size_t file) {
            return file < trades_from ? "book updates" : file < funding_from ? "trades" : "funding rates";
        };
        std::vector<FileRead> reads(paths.size());
        std::vector<std::unique_ptr<BacktestData>> data;
        std::vector<std::unique_ptr<BacktestData>> books; // added after the trades
        std::vector<sim::BookQuoteStats> book_stats(options.books.size());
        for (std::size_t i = 0; i < options.books.size(); ++i) {
            auto reader = store::BookReader::open(paths[i], inputs.book_columns(spec));
            if (!reader) {
                reporter.error("error: {}: {}", paths[i], reader.error().detail);
                return 2;
            }
            books.push_back(std::make_unique<BookFile>(Tracked<store::BookReader>(std::move(*reader), reads[i]), book_stats[i]));
        }
        for (std::size_t i = trades_from; i < funding_from; ++i) {
            auto reader = store::TradeReader::open(paths[i], inputs.trade_columns(spec));
            if (!reader) {
                reporter.error("error: {}: {}", paths[i], reader.error().detail);
                return 2;
            }
            data.push_back(std::make_unique<TradeFile>(Tracked<store::TradeReader>(std::move(*reader), reads[i])));
        }
        std::ranges::move(books, std::back_inserter(data));
        for (std::size_t i = funding_from; i < paths.size(); ++i) {
            auto reader = store::FundingReader::open(paths[i], inputs.funding_columns(spec));
            if (!reader) {
                reporter.error("error: {}: {}", paths[i], reader.error().detail);
                return 2;
            }
            data.push_back(std::make_unique<FundingFile>(Tracked<store::FundingReader>(std::move(*reader), reads[i])));
        }
        if (options.books.empty()) {
            reporter.info("no order books: market orders fill at the last trade's price, the spread not paid");
        }
        if (options.funding.empty() && std::holds_alternative<CryptoPerpetual>(instrument)) {
            reporter.info("no funding rates: the position pays no funding");
        }

        sim::SimulatedExchangeConfig terms{.latency = options.latency,
                                           .matching = {.touch = options.touch, .slippage_ticks = options.slippage_ticks},
                                           .fees = {.maker_ppm = options.maker_fee_ppm, .taker_ppm = options.taker_fee_ppm},
                                           .deposits = {{.currency = settlement, .amount = Money<>(deposit->raw(), deposit->precision())}}};
        const auto result = run_plan(*plan, std::move(*instruments), std::move(terms), std::move(data), reporter);
        if (!result) {
            reporter.error("error: {}", result.error().detail);
            return 2;
        }
        report(*result, *plan, reporter);
        for (std::size_t i = 0; i < book_stats.size(); ++i) {
            const sim::BookQuoteStats& made = book_stats[i];
            reporter.info("{}: {} book updates, {} quotes made of them{}{}", paths[i], made.updates, made.quotes,
                          made.refused > 0 ? std::format(", {} updates out of turn", made.refused) : "", made.crossed > 0 ? std::format(", {} crossed books", made.crossed) : "");
        }

        for (std::size_t i = funding_from; i < reads.size(); ++i) {
            reporter.info("{}: {} funding rates", paths[i], reads[i].items);
        }
        for (std::size_t i = trades_from; i < funding_from; ++i) {
            if (reads[i].skipped != 0) {
                reporter.info("{}: {} trades, {} rows of no size left out", paths[i], reads[i].items, reads[i].skipped);
            }
        }

        int code = 0;
        if (options.out) {
            if (const auto written = write_results(*options.out, *result); !written) {
                reporter.error("error: {}", written.error().detail);
                code = 1;
            } else {
                reporter.info("{}: trades.csv of {} round trips, equity.csv", *options.out, result->trades.size());
            }
        }

        // The backtest ends for a file where its reader stopped, so whether each was read
        // through is the reader's to say.
        for (std::size_t i = 0; i < reads.size(); ++i) {
            if (reads[i].error) {
                reporter.error("error: {} stopped after {} {}: {}", paths[i], reads[i].items, items_of(i), reads[i].error->detail);
                code = 1;
            }
        }
        return code;
    }
}
