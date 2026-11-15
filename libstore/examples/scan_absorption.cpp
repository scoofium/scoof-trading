// Replays trades and an order book through a backtest, and prints where the best bid or ask
// absorbed the flow against it: how a strategy feeds indicator::Absorption from its trades and
// quotes, the quotes being those the replayed book makes (sim::BookQuoteSource).
//
// It also asks whether liquidations make such a level worth following. Each level absorbing is
// a signal, of buying at the bid or selling at the ask, sorted by whether the flow it absorbed
// was partly forced: whether the venue pushed liquidations of that side's positions (longs at
// the bid, shorts at the ask) within the window, as indicator::LiquidationFlow tells. What the
// mid did over the next `hold` seconds, the signal's way, is summed up for each kind: if
// following absorbed liquidations is worth it, the first should do better than the second.
// Liquidations are a sample of those that happened, as venues push, so "without" may hold some.
//
// Usage:
//   scan_absorption [trades file] [order book file] [symbol] [ratio] [window seconds] [hold seconds]
//       Binance's files, as data/ records them; they have no liquidations. Defaults:
//       data/SOLUSDT_trades_20261007_00.parquet data/SOLUSDT_orderbook_20261007_00.parquet
//       SOLUSDT 3 10 60
//   scan_absorption --recording DIR --price-precision N --size-precision N [terms]
//       a recording of scoof_collector, its directory named for its instrument, as
//       recordings/BTCUSDT-LINEAR.BYBIT: its trades, its books (else its quotes) and its
//       liquidations, every file of each, at the instrument's precisions
//   scan_absorption --synthetic [--seed N] [--hours N] [terms]
//       a synthetic market with the effect planted, see synthetic_flow.h: to see the scan find it
//   terms: [--ratio R] [--window SECONDS] [--hold SECONDS]
// A level is a signal once, when it has taken `ratio` times what it showed within the window
// and kept at least half of that.

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <memory>
#include <optional>
#include <print>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "binance_books.h"
#include "binance_trades.h"
#include "engine/indicator/Absorption.h"
#include "engine/indicator/AbsorptionSide.h"
#include "engine/indicator/Inputs.h"
#include "engine/indicator/LiquidationFlow.h"
#include "model/book/OrderBookDeltas.h"
#include "model/domain/Currency.h"
#include "model/domain/Price.h"
#include "model/instrument/CryptoPerpetual.h"
#include "model/instrument/CurrencyPair.h"
#include "model/instrument/Instruments.h"
#include "model/liquidation/Liquidation.h"
#include "model/tick/QuoteTick.h"
#include "model/tick/TradeTick.h"
#include "sim/backtest/Backtest.h"
#include "sim/data/BookQuoteSource.h"
#include "sim/data/ReaderSource.h"
#include "store/columns/BookColumns.h"
#include "store/columns/LiquidationColumns.h"
#include "store/columns/QuoteColumns.h"
#include "store/columns/TradeColumns.h"
#include "store/reader/BookReader.h"
#include "store/reader/ChainedReader.h"
#include "store/reader/LiquidationReader.h"
#include "store/reader/QuoteReader.h"
#include "store/reader/TradeReader.h"
#include "store/recording/RecordingFiles.h"
#include "synthetic_flow.h"
#include "tools/str/WholeNumber.h"

namespace {
    using namespace std::chrono_literals;
    using scoof::Liquidation;
    using scoof::OrderBookDeltas;
    using scoof::QuoteTick;
    using scoof::TradeTick;
    using scoof::indicator::AbsorptionSide;
    using Backtest = scoof::sim::Backtest<QuoteTick, TradeTick, OrderBookDeltas, Liquidation>;

    template<typename Reader>
    using Source = scoof::sim::ReaderSource<Reader, QuoteTick, TradeTick, OrderBookDeltas, Liquidation>;
    template<typename Reader>
    using BookSource = scoof::sim::BookQuoteSource<Reader, QuoteTick, TradeTick, OrderBookDeltas, Liquidation>;
    template<typename Reader, typename Columns>
    using Files = scoof::store::ChainedReader<Reader, Columns>;

    // What makes a signal, and how long what came of it is watched.
    struct Terms final {
        double ratio = 3.0;
        std::chrono::milliseconds window = 10s;
        std::chrono::milliseconds hold = 60s;
    };

    // A level absorbing, and what came of it.
    struct Signal final {
        std::chrono::milliseconds at{};
        int direction = 0;      // 1, the bid absorbed selling: buy; -1, the ask absorbed buying: sell
        double mid = 0.0;       // when it was found
        double forced = 0.0;    // of the absorbed side's positions, liquidated within the window
        std::size_t forced_count = 0;
        std::optional<double> moved_bps; // the mid's move `hold` on, the signal's way; none before its end
    };

    // Feeds the indicators the instrument's trades, quotes and liquidations, and prints each
    // level the first time it is absorbing.
    class Scan final: public Backtest::Strategy {
    public:
        Scan(const Backtest::Context context, std::string instrument, const Terms& terms):
            Strategy("scan-absorption", context),
            _instrument(std::move(instrument)),
            _terms(terms),
            _absorption(terms.window),
            _liquidations(terms.window) {}

        [[nodiscard]]
        const std::vector<Signal>& signals() const noexcept {
            return _signals;
        }

        [[nodiscard]]
        std::size_t liquidations() const noexcept {
            return _liquidations_seen;
        }

    protected:
        void on_start() override {
            if (!subscribe<TradeTick>(_instrument) || !subscribe<QuoteTick>(_instrument) || !subscribe<Liquidation>(_instrument)) {
                std::println(stderr, "could not subscribe to {}", _instrument);
            }
        }

        void on_trade(const TradeTick& trade) override {
            _absorption.update(scoof::indicator::input::flow(trade));
            _liquidations.expire(trade.ts_venue());
            look(trade.ts_venue().since_epoch());
        }

        void on_quote(const QuoteTick& quote) override {
            _absorption.update(scoof::indicator::input::flow(quote));
            _liquidations.expire(quote.ts_venue());
            _mid = scoof::indicator::input::mid(quote);
            settle(quote.ts_venue().since_epoch());
            look(quote.ts_venue().since_epoch());
        }

        void on_liquidation(const Liquidation& liquidation) override {
            _liquidations.update(liquidation);
            ++_liquidations_seen;
        }

    private:
        void look(const std::chrono::milliseconds at) {
            tell("bid", "selling", 1, _absorption.value().bid, _told_bid, at);
            tell("ask", "buying", -1, _absorption.value().ask, _told_ask, at);
        }

        // A signal of `side`, once for as long as it stands at one price.
        void tell(const std::string_view name, const std::string_view flow, const int direction, const AbsorptionSide& side, scoof::Price<>& told,
                  const std::chrono::milliseconds at) {
            if (!_mid || side.ratio() < _terms.ratio || side.refilled < side.absorbed / 2 || side.level == told) {
                return;
            }
            told = side.level;
            const auto& liquidated = _liquidations.value();
            const Signal signal{
                .at = at,
                .direction = direction,
                .mid = *_mid,
                .forced = direction > 0 ? liquidated.longs : liquidated.shorts,
                .forced_count = direction > 0 ? liquidated.long_count : liquidated.short_count,
                .moved_bps = std::nullopt,
            };
            _signals.push_back(signal);
            std::println("{:%F %H:%M:%S}  {} {}  {} absorbed: {:.3f} into {:.3f} shown ({:.1f}x), {:.0f}% kept; {}", std::chrono::sys_time<std::chrono::milliseconds>(at), name,
                         side.level, flow, side.absorbed, side.shown, side.ratio(), 100.0 * side.refilled / side.absorbed,
                         signal.forced_count == 0 ? std::string("no liquidations")
                                                  : std::format("{} {} liquidated, {:.3f}", signal.forced_count, direction > 0 ? "longs" : "shorts", signal.forced));
        }

        // What came of the signals whose hold has ended by `at`, at the mid now.
        void settle(const std::chrono::milliseconds at) {
            while (_settled < _signals.size() && _signals[_settled].at + _terms.hold <= at) {
                Signal& signal = _signals[_settled++];
                signal.moved_bps = signal.direction * (*_mid - signal.mid) / signal.mid * 10'000.0;
            }
        }

        std::string _instrument;
        Terms _terms;
        scoof::indicator::Absorption _absorption;
        scoof::indicator::LiquidationFlow _liquidations;
        std::optional<double> _mid;
        scoof::Price<> _told_bid{0, 0};
        scoof::Price<> _told_ask{0, 0};
        std::vector<Signal> _signals;
        std::size_t _settled = 0; // of `_signals`, those whose outcome is known: the first
        std::size_t _liquidations_seen = 0;
    };

    // One line of the summary: the signals of one kind, and what came of them.
    void summarize(const std::string_view kind, const std::vector<Signal>& signals, const bool forced) {
        std::vector<double> moves;
        for (const Signal& signal: signals) {
            if (signal.moved_bps && (signal.forced_count > 0) == forced) {
                moves.push_back(*signal.moved_bps);
            }
        }
        if (moves.empty()) {
            std::println("  {:<18} {:>5}", kind, 0);
            return;
        }
        std::ranges::sort(moves);
        double sum = 0.0;
        for (const double move: moves) {
            sum += move;
        }
        const std::size_t half = moves.size() / 2;
        const double median = moves.size() % 2 == 1 ? moves[half] : (moves[half - 1] + moves[half]) / 2.0;
        const auto up = std::ranges::count_if(moves, [](const double move) { return move > 0.0; });
        std::println("  {:<18} {:>5} {:>+10.2f} {:>+10.2f} {:>7.0f}%", kind, moves.size(), sum / static_cast<double>(moves.size()), median,
                     100.0 * static_cast<double>(up) / static_cast<double>(moves.size()));
    }

    void report(const Scan& scan, const Terms& terms) {
        const auto& signals = scan.signals();
        const auto open = std::ranges::count_if(signals, [](const Signal& signal) { return !signal.moved_bps; });
        std::println("{} signals at {}x within {}, {} liquidations seen; the mid {} on, the signal's way, in basis points ({} too near the end):", signals.size(),
                     terms.ratio, std::chrono::duration_cast<std::chrono::seconds>(terms.window), scan.liquidations(),
                     std::chrono::duration_cast<std::chrono::seconds>(terms.hold), open);
        std::println("  {:<18} {:>5} {:>10} {:>10} {:>8}", "", "n", "mean", "median", "up");
        summarize("with liquidations", signals, true);
        summarize("without", signals, false);
    }

    // A perpetual of `id`, settled in USDT, at the precisions given: what the scan needs of an
    // instrument it does not trade.
    scoof::Instruments perpetual(const scoof::InstrumentId& id, const scoof::FixedPrecision price, const scoof::FixedPrecision size) {
        const auto spec = scoof::InstrumentSpec::from(id, scoof::Price<>(1, price), scoof::Quantity<>(1, size), scoof::Quantity<>(1, size));
        const auto usdt = scoof::Currency::from(8, "USDT");
        scoof::Instruments out;
        out.add(scoof::Instrument(*scoof::CryptoPerpetual::from(*spec, *scoof::Currency::from(8, "BASE"), *usdt, *usdt)));
        return out;
    }

    // The spot pair `symbol` on Binance, quoted in USDT, at the precisions the files are read at.
    scoof::Instruments binance_pair(const scoof::InstrumentId& id) {
        const auto spec = scoof::InstrumentSpec::from(id, scoof::Price<>(1, 2), scoof::Quantity<>(1, 3), scoof::Quantity<>(1, 3));
        const auto base = scoof::Currency::from(8, id.value().substr(0, id.value().find("USDT")));
        const auto quote = scoof::Currency::from(8, "USDT");
        scoof::Instruments out;
        out.add(scoof::Instrument(*scoof::CurrencyPair::from(*spec, *base, *quote)));
        return out;
    }

    // Reads the terms, and whatever else `more` takes, from `args`, as "--name value" pairs;
    // false, having said why, for any it does not know.
    template<typename More>
    bool read_flags(const std::span<const std::string_view> args, Terms& terms, More&& more) {
        for (std::size_t i = 0; i < args.size(); i += 2) {
            const std::string_view name = args[i];
            if (i + 1 == args.size()) {
                std::println(stderr, "error: {} takes a value", name);
                return false;
            }
            const std::string_view value = args[i + 1];
            const auto seconds = scoof::whole_number<std::int64_t>(value);
            if (name == "--ratio") {
                terms.ratio = std::strtod(std::string(value).c_str(), nullptr);
            } else if (name == "--window" && seconds && *seconds > 0) {
                terms.window = std::chrono::seconds(*seconds);
            } else if (name == "--hold" && seconds && *seconds > 0) {
                terms.hold = std::chrono::seconds(*seconds);
            } else if (!more(name, value)) {
                std::println(stderr, "error: {} {} is not an option of this mode, or not its value", name, value);
                return false;
            }
        }
        if (terms.ratio <= 0.0) {
            std::println(stderr, "error: the ratio must be above zero");
            return false;
        }
        return true;
    }

    int scan_synthetic(const std::span<const std::string_view> args) {
        Terms terms;
        scoof::store::examples::SyntheticFlowConfig config;
        const bool read = read_flags(args, terms, [&](const std::string_view name, const std::string_view value) {
            const auto number = scoof::whole_number<std::uint32_t>(value);
            if (name == "--seed" && number) {
                config.seed = *number;
            } else if (name == "--hours" && number && *number > 0) {
                config.length = std::chrono::hours(*number);
            } else {
                return false;
            }
            return true;
        });
        if (!read) {
            return 2;
        }
        const auto instrument = *scoof::InstrumentId::from("SYNTHUSDT-PERP.SIM");
        Backtest backtest(perpetual(instrument, 2, 3));
        backtest.add_data(scoof::store::examples::synthetic_flow<QuoteTick, TradeTick, OrderBookDeltas, Liquidation>(instrument, config));
        const auto& scan = static_cast<Scan&>(backtest.add_strategy(std::make_unique<Scan>(backtest.context(), std::string(instrument.value()), terms)));
        const auto result = backtest.run();
        std::println("{} items replayed of {}h of a synthetic market, seed {}", result.items, config.length.count(), config.seed);
        report(scan, terms);
        return 0;
    }

    // Each kind's files, read as one at the instrument's precisions; nothing if it has none.
    template<typename Reader, typename Columns>
    std::expected<std::optional<Files<Reader, Columns>>, scoof::store::StoreError> chained(const std::vector<std::filesystem::path>& paths, Columns columns,
                                                                                        const scoof::FixedPrecision price, const scoof::FixedPrecision size) {
        if (paths.empty()) {
            return std::nullopt;
        }
        columns.price_precision = price;
        if constexpr (requires { columns.size_precision; }) {
            columns.size_precision = size;
        }
        return Files<Reader, Columns>::open(paths, std::move(columns)).transform([](auto reader) { return std::optional(std::move(reader)); });
    }

    int scan_recording(const std::filesystem::path& directory, const std::span<const std::string_view> args) {
        Terms terms;
        std::optional<scoof::FixedPrecision> price;
        std::optional<scoof::FixedPrecision> size;
        const bool read = read_flags(args, terms, [&](const std::string_view name, const std::string_view value) {
            const auto number = scoof::whole_number<std::uint8_t>(value);
            if (name == "--price-precision" && number && *number <= 18) {
                price = *number;
            } else if (name == "--size-precision" && number && *number <= 18) {
                size = *number;
            } else {
                return false;
            }
            return true;
        });
        if (!read) {
            return 2;
        }
        const auto instrument = scoof::InstrumentId::from(directory.filename().string());
        if (!instrument || !price || !size) {
            std::println(stderr, "error: {} is no recording's directory, named for its instrument, or a precision is not given", directory.string());
            return 2;
        }
        const auto files = scoof::store::find_recording(directory, *instrument);
        if (!files) {
            std::println(stderr, "error: {}", files.error().detail);
            return 1;
        }
        auto trades = chained<scoof::store::TradeReader>(files->trades, scoof::store::TradeColumns{}, *price, *size);
        auto books = chained<scoof::store::BookReader>(files->books, scoof::store::BookColumns{}, *price, *size);
        auto quotes = chained<scoof::store::QuoteReader>(files->books.empty() ? files->quotes : std::vector<std::filesystem::path>{}, scoof::store::QuoteColumns{}, *price, *size);
        auto liquidations = chained<scoof::store::LiquidationReader>(files->liquidations, scoof::store::LiquidationColumns{}, *price, *size);
        for (const auto* error: {trades ? nullptr : &trades.error(), books ? nullptr : &books.error(), quotes ? nullptr : &quotes.error(),
                                 liquidations ? nullptr : &liquidations.error()}) {
            if (error != nullptr) {
                std::println(stderr, "error: {}", error->detail);
                return 1;
            }
        }
        if (!*trades || (!*books && !*quotes)) {
            std::println(stderr, "error: {} has no trades, or neither books nor quotes", directory.string());
            return 1;
        }

        // The books first, so that of a trade and a book update of one time, the trade meets
        // the book as it stood.
        Backtest backtest(perpetual(*instrument, *price, *size));
        if (*books) {
            backtest.add_data(std::make_unique<BookSource<Files<scoof::store::BookReader, scoof::store::BookColumns>>>(std::move(**books)));
        } else {
            backtest.add_data(std::make_unique<Source<Files<scoof::store::QuoteReader, scoof::store::QuoteColumns>>>(std::move(**quotes)));
        }
        backtest.add_data(std::make_unique<Source<Files<scoof::store::TradeReader, scoof::store::TradeColumns>>>(std::move(**trades)));
        if (*liquidations) {
            backtest.add_data(std::make_unique<Source<Files<scoof::store::LiquidationReader, scoof::store::LiquidationColumns>>>(std::move(**liquidations)));
        }
        const auto& scan = static_cast<Scan&>(backtest.add_strategy(std::make_unique<Scan>(backtest.context(), std::string(instrument->value()), terms)));
        const auto result = backtest.run();
        std::println("{} items replayed of {}: {} files of trades, {} of books, {} of quotes, {} of liquidations", result.items, directory.string(), files->trades.size(),
                     files->books.size(), files->books.empty() ? files->quotes.size() : 0, files->liquidations.size());
        report(scan, terms);
        return 0;
    }

    int scan_binance(const std::span<const std::string_view> args) {
        const auto arg = [&](const std::size_t i, const std::string_view fallback) { return i < args.size() ? std::string(args[i]) : std::string(fallback); };
        const std::string trades_path = arg(0, SCOOF_DATA_DIR "/SOLUSDT_trades_20261007_00.parquet");
        const std::string books_path = arg(1, SCOOF_DATA_DIR "/SOLUSDT_orderbook_20261007_00.parquet");
        const std::string symbol = arg(2, "SOLUSDT");
        Terms terms;
        terms.ratio = std::strtod(arg(3, "3").c_str(), nullptr);
        terms.window = std::chrono::seconds(std::atoi(arg(4, "10").c_str()));
        terms.hold = std::chrono::seconds(std::atoi(arg(5, "60").c_str()));
        const auto instrument = scoof::InstrumentId::from(symbol, "BINANCE");
        if (!instrument || !symbol.ends_with("USDT") || terms.ratio <= 0.0 || terms.window.count() <= 0 || terms.hold.count() <= 0) {
            std::println(stderr, "error: {} is not a USDT pair's symbol, or the ratio, the window or the hold is not above zero", symbol);
            return 1;
        }

        auto trades = scoof::store::TradeReader::open(trades_path, scoof::store::examples::binance_trades());
        auto books = scoof::store::BookReader::open(books_path, scoof::store::examples::binance_books());
        if (!trades || !books) {
            std::println(stderr, "error: {}", trades ? books.error().detail : trades.error().detail);
            return 1;
        }

        // The books first, so that of a trade and a book update of one time, the trade meets the
        // book as it stood.
        Backtest backtest(binance_pair(*instrument));
        auto book_source = std::make_unique<BookSource<scoof::store::BookReader>>(std::move(*books));
        auto trade_source = std::make_unique<Source<scoof::store::TradeReader>>(std::move(*trades));
        const auto& read_books = *book_source;
        const auto& read_trades = *trade_source;
        backtest.add_data(std::move(book_source));
        backtest.add_data(std::move(trade_source));
        const auto& scan = static_cast<Scan&>(backtest.add_strategy(std::make_unique<Scan>(backtest.context(), std::string(instrument->value()), terms)));

        const auto result = backtest.run();

        if (read_books.reader().error() || read_trades.reader().error()) {
            std::println(stderr, "stopped early: {}", read_books.reader().error() ? read_books.reader().error()->detail : read_trades.reader().error()->detail);
            return 1;
        }
        std::println("{} items replayed: {} book updates making {} quotes, {} trades", result.items, read_books.stats().updates, read_books.stats().quotes,
                     read_trades.reader().count());
        report(scan, terms);
        return 0;
    }
}

int main(const int argc, char** argv) {
    const std::vector<std::string_view> args(argv + 1, argv + argc);
    if (!args.empty() && args[0] == "--synthetic") {
        return scan_synthetic(std::span(args).subspan(1));
    }
    if (!args.empty() && args[0] == "--recording") {
        if (args.size() < 2) {
            std::println(stderr, "error: --recording takes a directory");
            return 2;
        }
        return scan_recording(std::filesystem::path(args[1]), std::span(args).subspan(2));
    }
    return scan_binance(args);
}
