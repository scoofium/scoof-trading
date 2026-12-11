// Runs Binance's MarketFeed for one USDⓈ-M contract and prints all the model's data it makes of
// it: quotes, trades, closed bars, the top of its order book, kept from a REST snapshot and the
// stream's changes after it, its funding rate and the liquidations Binance pushes, live, after
// the latest bars fetched as history. Says when a stream drops and when it is back. Stops on
// Ctrl+C or SIGTERM, or after --seconds.
//
// Usage: binance_feed [--seconds N] [--testnet] [--bars SPEC] [--history N] [SYMBOL]
//   defaults: --bars 1-MINUTE-LAST --history 5 BTCUSDT
//   bars:     1/3/5/15/30-MINUTE, 1/2/4/6/8/12-HOUR or 1-DAY, of LAST prices

#include <chrono>
#include <csignal>
#include <cstddef>
#include <format>
#include <optional>
#include <print>
#include <string>
#include <string_view>

#include "adapter/binance/Environment.h"
#include "adapter/binance/feed/MarketFeed.h"
#include "adapter/binance/instrument/Symbology.h"
#include "adapter/common/rest/RestFetch.h"
#include "connect/https/HttpsClient.h"
#include "connect/io/IOContext.h"
#include "connect/io/Timer.h"
#include "model/book/OrderBook.h"

namespace {
    namespace adapter = scoof::adapter;
    using Clock = std::chrono::steady_clock;

    void print(const std::string_view what, const scoof::Bar& bar) {
        std::println("{} {} at {} ms: o {} h {} l {} c {} volume {}", what, bar.bar_type().spec().to_string(), bar.ts_venue().since_epoch().count(), bar.open(), bar.high(),
                     bar.low(), bar.close(), bar.volume());
    }

    // An outage, once as it starts and once more as it ends.
    void print(const adapter::FeedOutage& outage) {
        std::println(stderr, "{} stream down at {} ms{}, of {} subscriptions", outage.stream, outage.since.count(),
                     outage.until ? std::format(", back at {} ms", outage.until->count()) : std::string(), outage.subscriptions.size());
    }
}

int main(const int argc, char** argv) {
    std::chrono::seconds duration{0};
    adapter::Environment environment = adapter::Environment::mainnet;
    std::string symbol = "BTCUSDT";
    std::string bars = "1-MINUTE-LAST";
    std::size_t history = 5;
    for (int i = 1; i < argc; ++i) {
        const std::string_view arg = argv[i];
        if (arg == "--seconds" && i + 1 < argc) {
            duration = std::chrono::seconds(std::stol(argv[++i]));
        } else if (arg == "--testnet") {
            environment = adapter::Environment::testnet;
        } else if (arg == "--bars" && i + 1 < argc) {
            bars = argv[++i];
        } else if (arg == "--history" && i + 1 < argc) {
            history = std::stoul(argv[++i]);
        } else if (!arg.starts_with("--")) {
            symbol = arg;
        } else {
            std::println(stderr, "usage: binance_feed [--seconds N] [--testnet] [--bars SPEC] [--history N] [SYMBOL]");
            return 2;
        }
    }
    const auto instrument_id = adapter::binance::instrument_id(symbol);
    if (!instrument_id) {
        std::println(stderr, "error: {} is no symbol", symbol);
        return 2;
    }
    const std::string id(instrument_id->value());
    const std::string bar_type = std::format("{}-{}-EXTERNAL", id, bars);

    const scoof::io::IOContext context;
    auto http = scoof::https::HttpsClient::create(context, {.host = std::string(adapter::binance::rest_host(environment))});
    if (!http) {
        std::println(stderr, "error: {}", http.error().message());
        return 1;
    }

    // Binance's best bid and ask change many times a second: one line a second of them, and of the book.
    std::size_t quotes = 0;
    Clock::time_point last_quote{};
    std::optional<scoof::OrderBook> book;
    Clock::time_point last_book{};
    scoof::Instruments instruments;
    scoof::Currencies currencies;
    adapter::binance::MarketFeed feed(context, adapter::fetch_with(*http), instruments, currencies, {.environment = environment},
        {
            .on_quote = [&](const scoof::QuoteTick& quote) {
                ++quotes;
                if (const auto now = Clock::now(); now - last_quote >= std::chrono::seconds(1)) {
                    last_quote = now;
                    std::println("quote {} x {} / {} x {} ({} so far)", quote.bid(), quote.bid_size(), quote.ask(), quote.ask_size(), quotes);
                }
            },
            .on_trade = [](const scoof::TradeTick& trade) {
                std::println("trade {:<6} {} at {}", trade.aggressor(), trade.size(), trade.price());
            },
            .on_bar = [](const scoof::Bar& bar) { print("bar", bar); },
            .on_book = [&](const scoof::OrderBookDeltas& deltas) {
                if (!book) {
                    book.emplace(deltas.instrument_id(), deltas.price_precision(), deltas.size_precision());
                }
                if (!book->apply(deltas)) {
                    std::println(stderr, "book update {} refused", deltas.sequence());
                    return;
                }
                const auto bid = book->best_bid();
                const auto ask = book->best_ask();
                if (const auto now = Clock::now(); bid && ask && now - last_book >= std::chrono::seconds(1)) {
                    last_book = now;
                    std::println("book {} x {} / {} x {}, {} bids, {} asks (update {})", bid->price, bid->size, ask->price, ask->size,
                                 book->levels(scoof::BookSide::Bid), book->levels(scoof::BookSide::Ask), deltas.sequence());
                }
            },
            .on_funding = [](const scoof::FundingRate& funding) {
                std::println("funding rate {} charged at {} ms", funding.rate(), funding.funding_time().since_epoch().count());
            },
            .on_liquidation = [](const scoof::Liquidation& liquidation) {
                std::println("liquidation of a {} {} at {}", liquidation.side(), liquidation.size(), liquidation.price());
            },
            .on_instrument_error = [](const adapter::binance::InstrumentLoadError& error) {
                std::println(stderr, "loading the contracts failed, trying again: {}", error.detail);
            },
            .on_disconnected = [](const adapter::FeedOutage& outage) { print(outage); },
            .on_reconnected = [](const adapter::FeedOutage& outage) { print(outage); },
        });

    // Asked for before start(), they wait for the contracts to load.
    if (!feed.subscribe_quotes(id) || !feed.subscribe_trades(id) || !feed.subscribe_bars(bar_type) || !feed.subscribe_book(id) || !feed.subscribe_funding(id) ||
        !feed.subscribe_liquidations(id)) {
        std::println(stderr, "error: Binance has no klines for {}", bars);
        return 2;
    }
    if (history != 0) {
        const bool asked = feed.request_bars(bar_type, {.limit = history}, [](const adapter::HistoryOutcome<scoof::Bar>& outcome) {
            if (!outcome) {
                std::println(stderr, "history failed: {}", outcome.error().detail);
                return;
            }
            for (const auto& bar: *outcome) {
                print("past", bar);
            }
        });
        if (!asked) {
            std::println(stderr, "error: no history of {}", bar_type);
        }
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
    std::println("{} messages: {} quotes, {} trades, {} bars, {} book updates, {} funding rates, {} liquidations; {} book resyncs, {} unconvertible, "
                 "{} unreadable, {} rejected, {} disconnects",
                 stats.messages, stats.quotes, stats.trades, stats.bars, stats.books, stats.funding_rates, stats.liquidations, stats.book_resyncs,
                 stats.unconvertible, stats.unreadable, stats.rejected, stats.disconnects);
    return 0;
}
