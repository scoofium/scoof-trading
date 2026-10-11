// Reads a file of Binance trades and prints its first trades and what they add up to: how many,
// over what time, the price range and volume-weighted average, and the volume each side took.
//
// Usage: read_trades [file] [count]
//   defaults: data/SOLUSDT_trades_20261007_00.parquet 5

#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <format>
#include <optional>
#include <print>
#include <string>

#include "binance_trades.h"
#include "model/tick/TradeTick.h"
#include "store/TradeReader.h"

namespace {
    using scoof::AggressorSide;
    using scoof::TradeTick;

    std::string utc(const std::chrono::milliseconds time) {
        return std::format("{:%F %T} UTC", std::chrono::sys_time<std::chrono::milliseconds>(time));
    }

    // A price or quantity as a double, only to sum up for show; the ticks keep exact decimals.
    template<typename F>
    double approx(const F value) {
        return static_cast<double>(value.raw()) / std::pow(10.0, value.precision());
    }

    const char* side(const AggressorSide aggressor) {
        switch (aggressor) {
            case AggressorSide::Buyer:       return "buy ";
            case AggressorSide::Seller:      return "sell";
            case AggressorSide::NoAggressor: break;
        }
        return "-   ";
    }
}

int main(const int argc, char** argv) {
    const std::string path = argc > 1 ? argv[1] : SCOOF_DATA_DIR "/SOLUSDT_trades_20261007_00.parquet";
    const long shown = argc > 2 ? std::strtol(argv[2], nullptr, 10) : 5;

    auto reader = scoof::store::TradeReader::open(path, scoof::store::examples::binance_trades());
    if (!reader) {
        std::println(stderr, "error: {}", reader.error().detail);
        return 1;
    }

    std::optional<TradeTick> first;
    std::optional<TradeTick> last;
    std::optional<TradeTick> high;
    std::optional<TradeTick> low;
    double notional = 0;
    double volume = 0;
    double bought = 0;
    double sold = 0;
    while (const auto trade = reader->next()) {
        if (reader->count() <= static_cast<std::uint64_t>(shown)) {
            std::println("{}  {}  {} {} @ {}  id {}", utc(trade->ts_event()), trade->instrument_id().value(), side(trade->aggressor()), trade->size(), trade->price(), trade->trade_id());
        }
        first = first.value_or(*trade);
        last = *trade;
        if (!high || trade->price() > high->price()) {
            high = *trade;
        }
        if (!low || trade->price() < low->price()) {
            low = *trade;
        }
        const double size = approx(trade->size());
        notional += approx(trade->price()) * size;
        volume += size;
        (trade->aggressor() == AggressorSide::Seller ? sold : bought) += size;
    }
    if (reader->error()) {
        std::println(stderr, "stopped after {} trades: {}", reader->count(), reader->error()->detail);
        return 1;
    }
    if (!first) {
        std::println("no trades");
        return 0;
    }

    std::println("...\n{} trades of {}, {} to {}", reader->count(), first->instrument_id().value(), utc(first->ts_event()), utc(last->ts_event()));
    std::println("open {}  high {}  low {}  close {}  vwap {:.4f}", first->price(), high->price(), low->price(), last->price(), notional / volume);
    std::println("volume {:.3f}: bought by takers {:.3f} ({:.1f}%), sold {:.3f}", volume, bought, 100 * bought / volume, sold);
    std::println("receive delay of the first trade: {}", first->ts_init() - first->ts_event());
    return 0;
}
