// Replays a file of Binance trades and one of its order book through a backtest, and prints
// where the best bid or ask absorbed the flow against it: how a strategy feeds
// indicator::Absorption from its trades and quotes, the quotes being those the replayed book
// makes (sim::BookQuoteSource).
//
// Usage: scan_absorption [trades file] [order book file] [symbol] [ratio] [window seconds]
//   defaults: data/SOLUSDT_trades_20261007_00.parquet data/SOLUSDT_orderbook_20261007_00.parquet
//             SOLUSDT 3 10
// A level is printed once, when it has taken `ratio` times what it showed within the window
// and kept at least half of that.

#include <chrono>
#include <cstdlib>
#include <format>
#include <memory>
#include <print>
#include <string>
#include <utility>

#include "binance_books.h"
#include "binance_trades.h"
#include "engine/indicator/Absorption.h"
#include "engine/indicator/AbsorptionSide.h"
#include "engine/indicator/Inputs.h"
#include "model/book/OrderBookDeltas.h"
#include "model/domain/Currency.h"
#include "model/domain/Price.h"
#include "model/instrument/CurrencyPair.h"
#include "model/instrument/Instruments.h"
#include "model/tick/QuoteTick.h"
#include "model/tick/TradeTick.h"
#include "sim/backtest/Backtest.h"
#include "sim/data/BookQuoteSource.h"
#include "sim/data/ReaderSource.h"
#include "store/reader/BookReader.h"
#include "store/reader/TradeReader.h"

namespace {
    using scoof::OrderBookDeltas;
    using scoof::QuoteTick;
    using scoof::TradeTick;
    using scoof::indicator::AbsorptionSide;
    using Backtest = scoof::sim::Backtest<QuoteTick, TradeTick, OrderBookDeltas>;
    using Trades = scoof::sim::ReaderSource<scoof::store::TradeReader, QuoteTick, TradeTick, OrderBookDeltas>;
    using Books = scoof::sim::BookQuoteSource<scoof::store::BookReader, QuoteTick, TradeTick, OrderBookDeltas>;

    // Feeds the indicator the instrument's trades and quotes, and prints each level the first
    // time it is absorbing.
    class Scan final: public Backtest::Strategy {
    public:
        Scan(const Backtest::Context context, std::string instrument, const double ratio, const std::chrono::milliseconds window):
            Strategy("scan-absorption", context),
            _instrument(std::move(instrument)),
            _ratio(ratio),
            _absorption(window) {}

        int found = 0;

    protected:
        void on_start() override {
            if (!subscribe<TradeTick>(_instrument) || !subscribe<QuoteTick>(_instrument)) {
                std::println(stderr, "could not subscribe to {}", _instrument);
            }
        }

        void on_trade(const TradeTick& trade) override {
            _absorption.update(scoof::indicator::input::flow(trade));
            look(trade.ts_venue().since_epoch());
        }

        void on_quote(const QuoteTick& quote) override {
            _absorption.update(scoof::indicator::input::flow(quote));
            look(quote.ts_venue().since_epoch());
        }

    private:
        void look(const std::chrono::milliseconds at) {
            tell("bid", "selling", _absorption.value().bid, _told_bid, at);
            tell("ask", "buying", _absorption.value().ask, _told_ask, at);
        }

        // Prints `side` once for as long as it stands at one price.
        void tell(const std::string_view name, const std::string_view flow, const AbsorptionSide& side, scoof::Price<>& told, const std::chrono::milliseconds at) {
            if (side.ratio() < _ratio || side.refilled < side.absorbed / 2 || side.level == told) {
                return;
            }
            told = side.level;
            ++found;
            std::println("{:%H:%M:%S}  {} {}  {} absorbed: {:.3f} into {:.3f} shown ({:.1f}x), {:.0f}% kept", std::chrono::sys_time<std::chrono::milliseconds>(at), name,
                         side.level, flow, side.absorbed, side.shown, side.ratio(), 100.0 * side.refilled / side.absorbed);
        }

        std::string _instrument;
        double _ratio;
        scoof::indicator::Absorption _absorption;
        scoof::Price<> _told_bid{0, 0};
        scoof::Price<> _told_ask{0, 0};
    };

    // The spot pair `symbol` on Binance, quoted in USDT, at the precisions the files are read at.
    scoof::Instruments instruments(const scoof::InstrumentId& id) {
        const auto spec = scoof::InstrumentSpec::from(id, scoof::Price<>(1, 2), scoof::Quantity<>(1, 3), scoof::Quantity<>(1, 3));
        const auto base = scoof::Currency::from(8, id.value().substr(0, id.value().find("USDT")));
        const auto quote = scoof::Currency::from(8, "USDT");
        scoof::Instruments out;
        out.add(scoof::Instrument(*scoof::CurrencyPair::from(*spec, *base, *quote)));
        return out;
    }
}

int main(const int argc, char** argv) {
    const std::string trades_path = argc > 1 ? argv[1] : SCOOF_DATA_DIR "/SOLUSDT_trades_20261007_00.parquet";
    const std::string books_path = argc > 2 ? argv[2] : SCOOF_DATA_DIR "/SOLUSDT_orderbook_20261007_00.parquet";
    const std::string symbol = argc > 3 ? argv[3] : "SOLUSDT";
    const double ratio = argc > 4 ? std::atof(argv[4]) : 3.0;
    const std::chrono::seconds window(argc > 5 ? std::atoi(argv[5]) : 10);
    const auto instrument = scoof::InstrumentId::from(symbol, "BINANCE");
    if (!instrument || !symbol.ends_with("USDT") || ratio <= 0.0 || window.count() <= 0) {
        std::println(stderr, "error: {} is not a USDT pair's symbol, or the ratio or the window is not above zero", symbol);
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
    Backtest backtest(instruments(*instrument));
    auto book_source = std::make_unique<Books>(std::move(*books));
    auto trade_source = std::make_unique<Trades>(std::move(*trades));
    const Books& read_books = *book_source;
    const Trades& read_trades = *trade_source;
    backtest.add_data(std::move(book_source));
    backtest.add_data(std::move(trade_source));
    auto& scan = static_cast<Scan&>(backtest.add_strategy(std::make_unique<Scan>(backtest.context(), std::string(instrument->value()), ratio, window)));

    const auto result = backtest.run();

    if (read_books.reader().error() || read_trades.reader().error()) {
        std::println(stderr, "stopped early: {}", read_books.reader().error() ? read_books.reader().error()->detail : read_trades.reader().error()->detail);
        return 1;
    }
    std::println("{} items replayed: {} book updates making {} quotes, {} trades; {} absorbing levels at {}x within {}", result.items, read_books.stats().updates,
                 read_books.stats().quotes, read_trades.reader().count(), scan.found, ratio, window);
    return 0;
}
