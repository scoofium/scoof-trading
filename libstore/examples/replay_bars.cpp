// Replays a file of Binance trades through a backtest, as a strategy would see them live, and
// prints the 1-minute bars the backtest builds from them: how a Parquet file becomes a
// backtest's data, through sim::ReaderSource.
//
// Usage: replay_bars [file] [symbol]
//   defaults: data/SOLUSDT_trades_20261007_00.parquet SOLUSDT

#include <chrono>
#include <format>
#include <memory>
#include <print>
#include <string>
#include <utility>

#include "binance_trades.h"
#include "model/bar/Bar.h"
#include "model/domain/Currency.h"
#include "model/instrument/CurrencyPair.h"
#include "model/instrument/Instruments.h"
#include "model/tick/QuoteTick.h"
#include "model/tick/TradeTick.h"
#include "sim/backtest/Backtest.h"
#include "sim/data/DataSource.h"
#include "sim/data/ReaderSource.h"
#include "store/TradeReader.h"

namespace {
    using scoof::Bar;
    using scoof::QuoteTick;
    using scoof::TradeTick;
    // Quotes too, though the file has none: the engine builds bars from either, so needs both
    // among its types.
    using Backtest = scoof::sim::Backtest<QuoteTick, TradeTick, Bar>;
    using Source = scoof::sim::ReaderSource<scoof::store::TradeReader, QuoteTick, TradeTick, Bar>;

    // Prints each 1-minute bar of `instrument`, built from its trades, at the time it closes. The
    // last minute of a file has no trade after it to close it, so is not among them.
    class PrintBars final: public Backtest::Strategy {
    public:
        PrintBars(const Backtest::Context context, std::string instrument):
            Strategy("print-bars", context),
            _bar_type(std::move(instrument) + "-1-MINUTE-LAST-INTERNAL") {}

        int bars = 0;

    protected:
        void on_start() override {
            if (!subscribe<Bar>(_bar_type)) {
                std::println(stderr, "could not subscribe to {}", _bar_type);
            }
        }

        void on_bar(const Bar& bar) override {
            ++bars;
            std::println("{:%H:%M}  O {}  H {}  L {}  C {}  V {}", std::chrono::sys_time<std::chrono::milliseconds>(bar.ts_event()), bar.open(), bar.high(), bar.low(), bar.close(), bar.volume());
        }

    private:
        std::string _bar_type;
    };

    // The spot pair `symbol` on Binance, quoted in USDT, at the precisions the trades are read at.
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
    const std::string path = argc > 1 ? argv[1] : SCOOF_DATA_DIR "/SOLUSDT_trades_20261007_00.parquet";
    const std::string symbol = argc > 2 ? argv[2] : "SOLUSDT";
    const auto instrument = scoof::InstrumentId::from(symbol, "BINANCE");
    if (!instrument || !symbol.ends_with("USDT")) {
        std::println(stderr, "error: {} is not a USDT pair's symbol", symbol);
        return 1;
    }

    auto reader = scoof::store::TradeReader::open(path, scoof::store::examples::binance_trades());
    if (!reader) {
        std::println(stderr, "error: {}", reader.error().detail);
        return 1;
    }

    Backtest backtest(instruments(*instrument));
    auto source = std::make_unique<Source>(std::move(*reader));
    const Source& trades = *source;
    backtest.add_data(std::move(source));
    auto& strategy = static_cast<PrintBars&>(backtest.add_strategy(std::make_unique<PrintBars>(backtest.context(), std::string(instrument->value()))));

    const auto result = backtest.run();

    // The backtest ends where the reader stopped, so whether it read the whole file is the
    // reader's to say.
    if (trades.reader().error()) {
        std::println(stderr, "stopped after {} trades: {}", trades.reader().count(), trades.reader().error()->detail);
        return 1;
    }
    std::println("{} trades replayed into {} bars", result.items, strategy.bars);
    return 0;
}
