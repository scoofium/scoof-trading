// Subscribes to topics of one of Bybit's public streams and prints what arrives, one line a
// message, reconnecting whenever the connection drops. Stops on Ctrl+C or SIGTERM, or after
// --seconds.
//
// Usage: bybit_stream [--seconds N] [category] [symbol | topic ...]
//   defaults: linear BTCUSDT
//   symbol:   every topic of it: orderbook.1.<symbol>, orderbook.50.<symbol>, publicTrade.<symbol>,
//             tickers.<symbol> (with the funding rate of a perpetual) and kline.1.<symbol>
//   topics:   orderbook.<depth>.<symbol>, publicTrade.<symbol>, tickers.<symbol>, kline.<interval>.<symbol>,
//             allLiquidation.<symbol> (contracts only: Bybit refuses a request with it for spot)

#include <chrono>
#include <csignal>
#include <algorithm>
#include <format>
#include <iterator>
#include <optional>
#include <print>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "adapter/bybit/feed/Streams.h"
#include "adapter/bybit/protocol/Topics.h"
#include "adapter/bybit/protocol/parser/WSParser.h"
#include "adapter/common/stream/StreamConnection.h"
#include "connect/io/IOContext.h"

namespace {
    namespace api = scoof::bybit;
    using namespace std::chrono_literals;

    // One line for each kind of message, the private kinds too, though they do not come on public
    // streams: a kind without a line does not compile, so none goes unseen.
    struct Printer final {
        void operator()(const api::OpResponse& response) const {
            std::println("{} {}{}", response.op, response.success ? "ok" : "failed: ", response.success ? "" : response.ret_msg);
        }

        void operator()(const api::OrderBookUpdate& book) const {
            const auto side = [](const std::vector<api::OrderBookLevel>& levels) {
                return levels.empty() ? std::string("-") : std::format("{} x {}", levels.front().price, levels.front().size);
            };
            std::println("book  {} {:<8}  bid {}  ask {}", book.symbol, to_string(book.type),
                         side(book.bids), side(book.asks));
        }

        void operator()(const api::PublicTrades& trades) const {
            for (const auto& trade: trades.trades) {
                std::println("trade {} {:<4} {} at {}", trade.symbol, to_string(trade.side), trade.size, trade.price);
            }
        }

        // A delta has only what changed: the rest is "-".
        void operator()(const api::Ticker& ticker) const {
            const auto value = [](const auto& field) { return field ? std::format("{}", *field) : std::string("-"); };
            std::println("ticker {} {:<8} last {} mark {} funding {} next at {}", ticker.symbol, to_string(ticker.type),
                         value(ticker.last_price), value(ticker.mark_price), value(ticker.funding_rate),
                         ticker.next_funding_time ? std::format("{} ms", ticker.next_funding_time->count()) : std::string("-"));
        }

        // The side is the position's: Buy is a long liquidated.
        void operator()(const api::Liquidations& liquidations) const {
            for (const auto& liquidation: liquidations.data) {
                std::println("liquidation {} {:<4} {} at {}", liquidation.symbol, to_string(liquidation.side), liquidation.size, liquidation.price);
            }
        }

        void operator()(const api::KlineUpdate& update) const {
            for (const auto& kline: update.klines) {
                std::println("kline {} {} o {} h {} l {} c {}{}", update.symbol, to_string(update.interval), kline.open, kline.high,
                             kline.low, kline.close, kline.confirm ? " closed" : "");
            }
        }

        // The private topics', which come only on the private stream, after a login: printed all
        // the same, so that no kind of message goes unseen.
        void operator()(const api::OrderUpdate& update) const {
            for (const auto& order: update.data) {
                std::println("order {} {} {} {} {} at {} {}, filled {}", order.symbol, order.order_link_id.empty() ? order.order_id : order.order_link_id,
                             to_string(order.side), to_string(order.order_type), order.qty, optional(order.price), to_string(order.status),
                             optional(order.cum_exec_qty));
            }
        }

        void operator()(const api::ExecutionUpdate& update) const {
            for (const auto& execution: update.data) {
                std::println("execution {} {} {} {} at {}, fee {}", execution.symbol, execution.exec_type.value_or("Trade"), to_string(execution.side),
                             execution.exec_qty, execution.exec_price, optional(execution.exec_fee));
            }
        }

        void operator()(const api::PositionUpdate& update) const {
            for (const auto& position: update.data) {
                std::println("position {} {} {} at {}, unrealised {}", position.symbol, position.side ? to_string(*position.side) : "flat", position.size,
                             optional(position.entry_price), optional(position.unrealised_pnl));
            }
        }

        void operator()(const api::WalletUpdate& update) const {
            for (const auto& wallet: update.data) {
                std::println("wallet {} equity {}, available {}", wallet.account_type, optional(wallet.total_equity), optional(wallet.total_available_balance));
                for (const auto& coin: wallet.coins) {
                    std::println("  {} balance {}, equity {}", coin.coin, optional(coin.wallet_balance), optional(coin.equity));
                }
            }
        }

    private:
        // A field, or "-" when it is absent.
        template<typename T>
        static std::string optional(const std::optional<T>& field) {
            return field ? std::format("{}", *field) : std::string("-");
        }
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
