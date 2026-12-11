// Subscribes to streams of Binance's USDⓈ-M market and prints what arrives, one line a message,
// as Binance sends it. Binance splits its streams in two routes, each a connection of its own:
// the books' ("public") and the rest's ("market"). Reconnects whenever a connection drops.
// Stops on Ctrl+C or SIGTERM, or after --seconds.
//
// Usage: binance_stream [--seconds N] [--testnet] [SYMBOL | STREAM ...]
//   defaults: BTCUSDT
//   SYMBOL:   every stream of it: @bookTicker, @depth@100ms, @aggTrade, @markPrice@1s,
//             @forceOrder and @kline_1m
//   STREAM:   one stream, as Binance names it, its symbol in lower case: btcusdt@bookTicker and
//             btcusdt@depth@100ms go to the public route; btcusdt@aggTrade, btcusdt@markPrice@1s,
//             btcusdt@forceOrder and btcusdt@kline_<interval> (1m, 5m, 1h, 1d, ...) to the market one

#include <algorithm>
#include <array>
#include <chrono>
#include <csignal>
#include <cstddef>
#include <format>
#include <iterator>
#include <memory>
#include <optional>
#include <print>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "adapter/binance/feed/MarketRoute.h"
#include "adapter/binance/feed/Streams.h"
#include "adapter/binance/protocol/StreamNames.h"
#include "adapter/binance/protocol/parser/WSParser.h"
#include "adapter/common/stream/StreamConnection.h"
#include "connect/io/IOContext.h"
#include "connect/io/Timer.h"

namespace {
    namespace api = scoof::binance;
    namespace adapter = scoof::adapter;
    using adapter::binance::MarketRoute;

    [[nodiscard]]
    std::string_view route_name(const MarketRoute route) noexcept {
        return route == MarketRoute::Public ? "public" : "market";
    }

    // One line for each kind of message, those of the user data stream too, though they do not
    // come on these streams: a kind without a line does not compile, so none goes unseen.
    struct Printer final {
        // The answer to a SUBSCRIBE, or Binance's refusal of a frame.
        void operator()(const api::StreamResponse& response) const {
            if (response.code) {
                std::println("refused: {} {}", *response.code, response.msg);
            } else {
                std::println("subscribed{}", response.id ? std::format(" (request {})", *response.id) : std::string());
            }
        }

        void operator()(const api::BookTicker& ticker) const {
            std::println("best  {} {} x {} / {} x {} (update {})", ticker.symbol, ticker.bid_price, ticker.bid_size, ticker.ask_price, ticker.ask_size,
                         ticker.update_id);
        }

        // A change of the book, not the book: a book starts from GET /fapi/v1/depth.
        void operator()(const api::DepthUpdate& update) const {
            std::println("depth {} updates {} to {}, {} bids and {} asks changed", update.symbol, update.first_update_id, update.final_update_id,
                         update.bids.size(), update.asks.size());
        }

        // The side is the taker's: a buyer that made was sold to.
        void operator()(const api::AggTrade& trade) const {
            std::println("trade {} {:<4} {} at {}{}", trade.symbol, trade.buyer_maker ? "SELL" : "BUY", trade.quantity, trade.price,
                         trade.last_trade_id > trade.first_trade_id ? std::format(" ({} merged)", trade.last_trade_id - trade.first_trade_id + 1) : std::string());
        }

        void operator()(const api::MarkPrice& mark) const {
            std::println("mark  {} {}, funding {}{}", mark.symbol, mark.mark_price, optional(mark.funding_rate),
                         mark.next_funding_time ? std::format(" at {} ms", mark.next_funding_time->count()) : std::string());
        }

        // The side is the liquidating order's: a sell closes a long.
        void operator()(const api::ForceOrder& order) const {
            std::println("liquidation {} {} {} at {}, {}", order.symbol, to_string(order.side), order.quantity, order.price, to_string(order.status));
        }

        void operator()(const api::KlineUpdate& update) const {
            const auto& kline = update.kline;
            std::println("kline {} {} o {} h {} l {} c {} volume {}{}", update.symbol, to_string(kline.interval), kline.open, kline.high, kline.low,
                         kline.close, kline.volume, kline.closed ? " closed" : "");
        }

        // The user data stream's, which come only on a connection of a listen key: printed all
        // the same.
        void operator()(const api::OrderUpdate& order) const {
            std::println("order {} {} {} {} {} at {} {} ({}), filled {}{}", order.symbol, order.client_order_id.empty() ? std::to_string(order.order_id) : order.client_order_id,
                         to_string(order.side), to_string(order.order_type), order.quantity, order.price, to_string(order.status), to_string(order.execution_type),
                         order.filled_quantity,
                         order.trade_id == 0 ? std::string() : std::format(", this fill {} at {}", order.last_filled_quantity, order.last_filled_price));
        }

        void operator()(const api::AccountUpdate& update) const {
            std::println("account update, {}", update.reason);
            for (const auto& balance: update.balances) {
                std::println("  {} wallet {}, cross {}", balance.asset, balance.wallet_balance, balance.cross_wallet_balance);
            }
            for (const auto& position: update.positions) {
                std::println("  position {} {} {} at {}, unrealised {}", position.symbol, to_string(position.position_side), position.amount,
                             position.entry_price, optional(position.unrealized_profit));
            }
        }

        void operator()(const api::ListenKeyExpired& expired) const {
            std::println("listen key {} expired", expired.listen_key);
        }

        void operator()(const api::OtherEvent& event) const {
            std::println("event {}", event.type);
        }

    private:
        // A field, or "-" when it is absent.
        template<typename T>
        static std::string optional(const std::optional<T>& field) {
            return field ? std::format("{}", *field) : std::string("-");
        }
    };

    // Every stream of `symbol`: its best bid and ask, its book's changes, its trades, its mark
    // price and funding, its liquidations and its one-minute klines.
    std::vector<std::string> streams_of(const std::string_view symbol) {
        return {
            api::book_ticker_stream(symbol),
            api::depth_stream(symbol),
            api::agg_trade_stream(symbol),
            api::mark_price_stream(symbol),
            api::force_order_stream(symbol),
            api::kline_stream(symbol, api::KlineInterval::Minute1),
        };
    }

    // Which route Binance serves `stream` on: the books' on the public one.
    MarketRoute route_of(const std::string_view stream) {
        return stream.contains("@bookTicker") || stream.contains("@depth") ? MarketRoute::Public : MarketRoute::Market;
    }

    // A route's stream, with the parser of what it receives.
    struct Stream final {
        Stream(const scoof::io::IOContext& context, const MarketRoute route, const adapter::Environment environment):
            connection(context, adapter::binance::market_stream_endpoint(route, environment), adapter::binance::market_stream_protocol(), {
                           .on_connected = [route] { std::println("{} stream connected", route_name(route)); },
                           .on_message = [this](const std::string_view frame) {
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
                       }) {}

        adapter::StreamConnection connection;
        api::WSParser parser;
    };
}

int main(const int argc, char** argv) {
    std::chrono::seconds duration{0};
    adapter::Environment environment = adapter::Environment::mainnet;
    std::vector<std::string> streams;
    for (int i = 1; i < argc; ++i) {
        const std::string_view arg = argv[i];
        if (arg == "--seconds" && i + 1 < argc) {
            duration = std::chrono::seconds(std::stol(argv[++i]));
        } else if (arg == "--testnet") {
            environment = adapter::Environment::testnet;
        } else if (arg.contains('@')) {
            streams.emplace_back(arg);
        } else if (!arg.starts_with("--")) {
            std::ranges::move(streams_of(arg), std::back_inserter(streams)); // a symbol
        } else {
            std::println(stderr, "usage: binance_stream [--seconds N] [--testnet] [SYMBOL | STREAM ...]");
            return 2;
        }
    }
    if (streams.empty()) {
        streams = streams_of("BTCUSDT");
    }

    // Each route's connection made only if one of its streams is asked for.
    const scoof::io::IOContext context;
    std::array<std::unique_ptr<Stream>, 2> routes;
    for (const auto& name: streams) {
        const MarketRoute route = route_of(name);
        auto& stream = routes[static_cast<std::size_t>(route)];
        if (!stream) {
            stream = std::make_unique<Stream>(context, route, environment);
        }
        stream->connection.subscribe(name);
    }
    for (const auto& stream: routes) {
        if (stream) {
            stream->connection.start();
        }
    }

    // Ctrl+C, or a termination request, closes the connections and ends the loop.
    const auto shutdown = [&] {
        for (const auto& stream: routes) {
            if (stream) {
                stream->connection.stop();
            }
        }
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
