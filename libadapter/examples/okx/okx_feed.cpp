// Runs OKX's MarketFeed for one instrument and prints the model's data it makes: quotes, trades
// and closed bars live, with the sizes of linear contracts in the base currency, after the
// latest bars fetched as history. Stops on Ctrl+C or SIGTERM, or after --seconds.
//
// Usage: okx_feed [--seconds N] [--bars SPEC] [--history N] [INST_ID]
//   defaults: --bars 1-MINUTE-LAST --history 5 BTC-USDT-SWAP
//   bars:     1-SECOND, 1/3/5/15/30-MINUTE, 1/2/4/6/12-HOUR or 1/2/3-DAY, of LAST prices

#include <chrono>
#include <csignal>
#include <cstddef>
#include <format>
#include <print>
#include <string>
#include <string_view>

#include "common/RestFetch.h"
#include "https/HttpsClient.h"
#include "io/IOContext.h"
#include "io/Timer.h"
#include "okx/Endpoints.h"
#include "okx/MarketFeed.h"
#include "okx/Symbology.h"

namespace {
    namespace api = scoof::okx;
    namespace adapter = scoof::adapter;
    using Clock = std::chrono::steady_clock;

    void print(const std::string_view what, const scoof::Bar& bar) {
        std::println("{} {} at {} ms: o {} h {} l {} c {} volume {}", what, bar.bar_type().spec().to_string(), bar.ts_event().count(), bar.open(), bar.high(),
                     bar.low(), bar.close(), bar.volume());
    }
}

int main(const int argc, char** argv) {
    std::chrono::seconds duration{0};
    std::string inst_id = "BTC-USDT-SWAP";
    std::string bars = "1-MINUTE-LAST";
    std::size_t history = 5;
    for (int i = 1; i < argc; ++i) {
        const std::string_view arg = argv[i];
        if (arg == "--seconds" && i + 1 < argc) {
            duration = std::chrono::seconds(std::stol(argv[++i]));
        } else if (arg == "--bars" && i + 1 < argc) {
            bars = argv[++i];
        } else if (arg == "--history" && i + 1 < argc) {
            history = std::stoul(argv[++i]);
        } else if (!arg.starts_with("--")) {
            inst_id = arg;
        } else {
            std::println(stderr, "usage: okx_feed [--seconds N] [--bars SPEC] [--history N] [INST_ID]");
            return 2;
        }
    }
    const std::string id = std::format("{}.{}", inst_id, adapter::okx::VENUE);
    const std::string bar_type = std::format("{}-{}-EXTERNAL", id, bars);

    const scoof::io::IOContext context;
    auto http = scoof::https::HttpsClient::create(context, {.host = std::string(api::REST_HOST)});
    if (!http) {
        std::println(stderr, "error: {}", http.error().message());
        return 1;
    }

    // OKX's best bid and ask change many times a second: one line a second of them.
    std::size_t quotes = 0;
    Clock::time_point last_quote{};
    scoof::Instruments instruments;
    scoof::Currencies currencies;
    adapter::okx::ContractSizes sizes;
    adapter::okx::MarketFeed feed(context, adapter::fetch_with(*http), instruments, currencies, sizes, {},
        {
            .on_quote = [&](const scoof::QuoteTick& quote) {
                ++quotes;
                if (const auto now = Clock::now(); now - last_quote >= std::chrono::seconds(1)) {
                    last_quote = now;
                    std::println("quote {} x {} / {} x {} ({} so far)", quote.bid(), quote.bid_size(), quote.ask(), quote.ask_size(), quotes);
                }
            },
            .on_trade = [](const scoof::TradeTick& trade) {
                std::println("trade {} {} at {}", trade.aggressor() == scoof::AggressorSide::Buyer ? "buy " : "sell", trade.size(), trade.price());
            },
            .on_bar = [](const scoof::Bar& bar) { print("bar", bar); },
            .on_instrument_error = [](const adapter::okx::InstrumentLoadError& error) {
                std::println(stderr, "loading the {} instruments failed, trying again: {}", to_string(error.inst_type), error.detail);
            },
        });

    // Asked for before start(), they wait for the instruments to load.
    if (!feed.subscribe_quotes(id) || !feed.subscribe_trades(id) || !feed.subscribe_bars(bar_type)) {
        std::println(stderr, "error: {} is not an OKX instrument id, or OKX has no candles for {}", inst_id, bars);
        return 2;
    }
    if (history != 0) {
        feed.request_bars(bar_type, {.limit = history}, [](const adapter::HistoryOutcome<scoof::Bar>& outcome) {
            if (!outcome) {
                std::println(stderr, "history failed: {}", outcome.error().detail);
                return;
            }
            for (const auto& bar: *outcome) {
                print("past", bar);
            }
        });
    }
    feed.start();

    const auto shutdown = [&] {
        feed.stop();
        context.stop();
    };
    auto signals = context.on_signals({SIGINT, SIGTERM}, [&](int) { shutdown(); });
    if (!signals) {
        std::println(stderr, "error: {}", signals.error().message());
        return 1;
    }
    scoof::io::Timer deadline;
    if (duration.count() != 0) {
        deadline = context.after(duration, shutdown);
    }
    context.run();

    const auto& stats = feed.stats();
    std::println("{} messages: {} quotes, {} trades, {} bars; {} unconvertible, {} unreadable, {} rejected, {} disconnects", stats.messages, stats.quotes,
                 stats.trades, stats.bars, stats.unconvertible, stats.unreadable, stats.rejected, stats.disconnects);
    return 0;
}
