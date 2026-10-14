// Subscribes to topics of one of Bybit's public streams and prints what arrives, one line a
// message, reconnecting whenever the connection drops. Stops on Ctrl+C or SIGTERM, or after
// --seconds.
//
// Usage: bybit_stream [--seconds N] [category] [symbol | topic ...]
//   defaults: linear BTCUSDT
//   symbol:   every topic of it: orderbook.1.<symbol>, orderbook.50.<symbol>, publicTrade.<symbol>,
//             tickers.<symbol> (with the funding rate of a perpetual) and kline.1.<symbol>
//   topics:   orderbook.<depth>.<symbol>, publicTrade.<symbol>, tickers.<symbol>, kline.<interval>.<symbol>

#include <chrono>
#include <csignal>
#include <algorithm>
#include <format>
#include <iterator>
#include <print>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "adapter/bybit/feed/Streams.h"
#include "adapter/common/stream/StreamConnection.h"
#include "io/IOContext.h"
#include "protocol/bybit/Topics.h"
#include "protocol/bybit/parser/WSParser.h"

namespace {
    namespace api = scoof::bybit;
    using namespace std::chrono_literals;

    // One line for each kind of message; the private kinds do not come on public streams.
    struct Printer final {
        void operator()(const api::OpResponse& response) const {
            std::println("{} {}{}", response.op, response.success ? "ok" : "failed: ", response.success ? "" : response.ret_msg);
        }

        void operator()(const api::OrderBookUpdate& book) const {
            const auto side = [](const std::vector<api::OrderBookLevel>& levels) {
                return levels.empty() ? std::string("-") : std::format("{} x {}", levels.front().price, levels.front().size);
            };
            std::println("book  {} {}  bid {}  ask {}", book.symbol, book.type == api::UpdateType::Snapshot ? "snapshot" : "delta   ",
                         side(book.bids), side(book.asks));
        }

        void operator()(const api::PublicTrades& trades) const {
            for (const auto& trade: trades.trades) {
                std::println("trade {} {} {} at {}", trade.symbol, trade.side == api::Side::Buy ? "buy " : "sell", trade.size, trade.price);
            }
        }

        // A delta has only what changed: the rest is "-".
        void operator()(const api::Ticker& ticker) const {
            const auto value = [](const auto& field) { return field ? std::format("{}", *field) : std::string("-"); };
            std::println("ticker {} {} last {} mark {} funding {} next at {}", ticker.symbol, ticker.type == api::UpdateType::Snapshot ? "snapshot" : "delta   ",
                         value(ticker.last_price), value(ticker.mark_price), value(ticker.funding_rate),
                         ticker.next_funding_time ? std::format("{} ms", ticker.next_funding_time->count()) : std::string("-"));
        }

        void operator()(const api::KlineUpdate& update) const {
            for (const auto& kline: update.klines) {
                std::println("kline {} {} o {} h {} l {} c {}{}", update.symbol, to_string(update.interval), kline.open, kline.high,
                             kline.low, kline.close, kline.confirm ? " closed" : "");
            }
        }

        template<typename Private>
        void operator()(const Private&) const {}
    };

    // Every public topic of `symbol`: its quotes' book and a deeper one, its trades, its ticker
    // and its one-minute klines.
    std::vector<std::string> topics_of(const std::string_view symbol) {
        return {api::orderbook_topic(1, symbol), api::orderbook_topic(50, symbol), api::public_trade_topic(symbol), api::ticker_topic(symbol),
                api::kline_topic(api::KlineInterval::Minute1, symbol)};
    }
}

int main(const int argc, char** argv) {
    std::chrono::seconds duration{0};
    api::Category category = api::Category::Linear;
    std::vector<std::string> topics;
    for (int i = 1; i < argc; ++i) {
        const std::string_view arg = argv[i];
        if (arg == "--seconds" && i + 1 < argc) {
            duration = std::chrono::seconds(std::stol(argv[++i]));
        } else if (const auto parsed = scoof::protocol::parse<api::Category>(arg); parsed && topics.empty()) {
            category = *parsed;
        } else if (arg.contains('.')) {
            topics.emplace_back(arg);
        } else {
            std::ranges::move(topics_of(arg), std::back_inserter(topics)); // a symbol
        }
    }
    if (topics.empty()) {
        topics = topics_of("BTCUSDT");
    }

    const scoof::io::IOContext context;
    api::WSParser parser;
    scoof::adapter::StreamConnection stream(context, scoof::adapter::bybit::public_stream_endpoint(category),
        scoof::adapter::bybit::public_stream_protocol(), {
            .on_connected = [] { std::println("connected"); },
            .on_message = [&](const std::string_view frame) {
                auto message = parser.parse(frame);
                if (!message) {
                    std::println(stderr, "unreadable: {} at '{}': {}", to_string(message.error().errc), message.error().field, frame);
                    return;
                }
                std::visit(Printer{}, *message);
            },
            .on_disconnected = [](const scoof::ws::WSCloseInfo& info, const std::chrono::milliseconds retry_in) {
                std::println(stderr, "disconnected: {} ({}); retrying in {} ms", info.error ? info.error.message() : "closed",
                             info.cause.message(), retry_in.count());
            },
        });
    for (const auto& topic: topics) {
        stream.subscribe(topic);
    }
    stream.start();

    // Ctrl+C, or a termination request, closes the connection and ends the loop.
    const auto shutdown = [&] {
        stream.stop();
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
    return 0;
}
