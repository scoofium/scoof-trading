// Runs Bybit's MarketFeed for one instrument and prints all the model's data it makes of it:
// quotes, trades, closed bars, the top of its order book, kept from the feed's deltas, and, of a
// perpetual, its funding rate, live, after the latest bars fetched as history. Stops on Ctrl+C or
// SIGTERM, or after --seconds.
//
// Usage: bybit_feed [--seconds N] [--bars SPEC] [--history N] [category] [SYMBOL]
//   defaults: --bars 1-MINUTE-LAST --history 5 linear BTCUSDT
//   category: spot, linear or inverse; spot has no funding
//   bars:     1/3/5/15/30-MINUTE, 1/2/4/6/12-HOUR or 1-DAY, of LAST prices

#include <chrono>
#include <csignal>
#include <cstddef>
#include <format>
#include <optional>
#include <print>
#include <string>
#include <string_view>

#include "adapter/bybit/feed/MarketFeed.h"
#include "adapter/bybit/instrument/Symbology.h"
#include "adapter/bybit/protocol/Endpoints.h"
#include "adapter/common/rest/RestFetch.h"
#include "connect/https/HttpsClient.h"
#include "connect/io/IOContext.h"
#include "connect/io/Timer.h"
#include "model/book/OrderBook.h"

namespace {
    namespace api = scoof::bybit;
    namespace adapter = scoof::adapter;
    using Clock = std::chrono::steady_clock;

    void print(const std::string_view what, const scoof::Bar& bar) {
        std::println("{} {} at {} ms: o {} h {} l {} c {} volume {}", what, bar.bar_type().spec().to_string(), bar.ts_venue().since_epoch().count(), bar.open(), bar.high(),
                     bar.low(), bar.close(), bar.volume());
    }
}

int main(const int argc, char** argv) {
    std::chrono::seconds duration{0};
    api::Category category = api::Category::Linear;
    std::string symbol = "BTCUSDT";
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
        } else if (const auto parsed = scoof::protocol::parse<api::Category>(arg); parsed && *parsed != api::Category::Option) {
            category = *parsed;
        } else if (!arg.starts_with("--")) {
            symbol = arg;
        } else {
            std::println(stderr, "usage: bybit_feed [--seconds N] [--bars SPEC] [--history N] [category] [SYMBOL]");
            return 2;
        }
    }
    const auto instrument = adapter::bybit::instrument_id(category, symbol);
    if (!instrument) {
        std::println(stderr, "error: {} is no Bybit symbol", symbol);
        return 2;
    }
    const std::string id(instrument->value());
    const std::string bar_type = std::format("{}-{}-EXTERNAL", id, bars);

    const scoof::io::IOContext context;
    auto http = scoof::https::HttpsClient::create(context, {.host = std::string(api::MAINNET_REST_HOST)});
    if (!http) {
        std::println(stderr, "error: {}", http.error().message());
        return 1;
    }

    // Bybit's best bid and ask change many times a second: one line a second of them, and of the book.
    std::size_t quotes = 0;
    Clock::time_point last_quote{};
    std::optional<scoof::OrderBook> book;
    Clock::time_point last_book{};
    scoof::Instruments instruments;
    scoof::Currencies currencies;
    adapter::bybit::MarketFeed feed(context, adapter::fetch_with(*http), instruments, currencies, {.categories = {category}},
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
                std::println("funding rate {} charged at {} ms, mark {}", funding.rate(), funding.funding_time().since_epoch().count(),
                             funding.mark_price() ? std::format("{}", *funding.mark_price()) : std::string("-"));
            },
            .on_instrument_error = [](const adapter::bybit::InstrumentLoadError& error) {
                std::println(stderr, "loading the {} instruments failed, trying again: {}", to_string(error.category), error.detail);
            },
        });

    // Asked for before start(), they wait for the instruments to load. Spot has no funding.
    if (!feed.subscribe_quotes(id) || !feed.subscribe_trades(id) || !feed.subscribe_bars(bar_type) || !feed.subscribe_book(id)) {
        std::println(stderr, "error: {} is not a Bybit instrument id, or Bybit has no klines for {}", id, bars);
        return 2;
    }
    if (!feed.subscribe_funding(id)) {
        std::println("{} is spot: no funding", id);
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
    std::println("{} messages: {} quotes, {} trades, {} bars, {} book updates, {} funding rates; {} book resyncs, {} unconvertible, {} unreadable, "
                 "{} rejected, {} disconnects",
                 stats.messages, stats.quotes, stats.trades, stats.bars, stats.books, stats.funding_rates, stats.book_resyncs, stats.unconvertible,
                 stats.unreadable, stats.rejected, stats.disconnects);
    return 0;
}
