// Subscribes to channels of OKX's public and business streams and prints what arrives, one line a
// message, as OKX sends it: sizes of swaps and futures in contracts. Reconnects whenever a
// connection drops. Stops on Ctrl+C or SIGTERM, or after --seconds.
//
// Usage: okx_stream [--seconds N] [--demo] [inst_id | channel:inst_id ...]
//   defaults: BTC-USDT-SWAP
//   inst_id:  every channel of it: bbo-tbt, books, tickers, trades-all and candle1m, and
//             funding-rate of a swap (an inst_id ending in -SWAP)
//   channels: bbo-tbt, books5, books, tickers, trades and funding-rate go to the public stream;
//             trades-all and candle<bar> (candle1m, candle1H, candle1Dutc, ...) to the business stream;
//             liquidation-orders, of an instrument type rather than an inst_id (liquidation-orders:SWAP),
//             to the public stream

#include <algorithm>
#include <array>
#include <chrono>
#include <csignal>
#include <format>
#include <iterator>
#include <memory>
#include <optional>
#include <print>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "adapter/common/stream/StreamConnection.h"
#include "adapter/okx/feed/StreamKind.h"
#include "adapter/okx/feed/Streams.h"
#include "adapter/okx/protocol/parser/WSParser.h"
#include "connect/io/IOContext.h"
#include "connect/io/Timer.h"

namespace {
    namespace api = scoof::okx;
    using scoof::adapter::okx::StreamKind;

    // One line for each kind of message, the private kinds too, though they do not come on these
    // streams: a kind without a line does not compile, so none goes unseen.
    struct Printer final {
        void operator()(const api::Event& event) const {
            if (event.ok()) {
                std::println("{} {}", to_string(event.event), event.arg ? std::format("{}:{}", event.arg->channel, event.arg->inst_id) : event.msg);
            } else {
                std::println("{} failed: {} {}", to_string(event.event), event.code, event.msg);
            }
        }

        // The answer to the "ping" sent every 20 seconds to keep the connection.
        void operator()(const api::Pong&) const {
            std::println("pong");
        }

        void operator()(const api::BookUpdate& update) const {
            const auto side = [](const std::vector<api::BookLevel>& levels) {
                return levels.empty() ? std::string("-") : std::format("{} x {}", levels.front().price, levels.front().size);
            };
            for (const auto& book: update.data) {
                std::println("book  {} {} {:<8}  bid {}  ask {}", update.arg.inst_id, update.arg.channel,
                             to_string(update.action), side(book.bids), side(book.asks));
            }
        }

        void operator()(const api::TradeUpdate& trades) const {
            for (const auto& trade: trades.data) {
                std::println("trade {} {:<4} {} at {}{}", trade.inst_id, to_string(trade.side), trade.size, trade.price,
                             trade.count > 1 ? std::format(" ({} merged)", trade.count) : std::string());
            }
        }

        void operator()(const api::TickerUpdate& tickers) const {
            for (const auto& ticker: tickers.data) {
                std::println("ticker {} last {}", ticker.inst_id, ticker.last_price ? std::format("{}", *ticker.last_price) : std::string("-"));
            }
        }

        void operator()(const api::FundingRateUpdate& update) const {
            for (const auto& funding: update.data) {
                std::println("funding {} rate {} at {} ms, next {}", funding.inst_id, funding.funding_rate ? std::format("{}", *funding.funding_rate) : std::string("-"),
                             funding.funding_time.count(), funding.next_funding_time ? std::format("at {} ms", funding.next_funding_time->count()) : std::string("-"));
            }
        }

        // The side is the closing order's: sell is a long liquidated.
        void operator()(const api::LiquidationUpdate& update) const {
            for (const auto& order: update.data) {
                for (const auto& detail: order.details) {
                    std::println("liquidation {} {} {} {} at {}", order.inst_id, detail.pos_side ? to_string(*detail.pos_side) : "-",
                                 detail.side ? to_string(*detail.side) : "-", detail.sz, detail.bk_px ? std::format("{}", *detail.bk_px) : std::string("-"));
                }
            }
        }

        void operator()(const api::CandleUpdate& update) const {
            for (const auto& candle: update.data) {
                std::println("candle {} {} o {} h {} l {} c {}{}", update.arg.inst_id, update.bar, candle.open, candle.high, candle.low, candle.close,
                             candle.confirm ? " closed" : "");
            }
        }

        // The private channels', which come only on the private stream, after a login: printed
        // all the same.
        void operator()(const api::OrderUpdate& update) const {
            for (const auto& order: update.data) {
                std::println("order {} {} {} {} {} at {} {}, filled {}{}", order.inst_id, order.cl_ord_id.empty() ? order.ord_id : order.cl_ord_id,
                             to_string(order.side), to_string(order.ord_type), order.size, optional(order.price), to_string(order.state), order.acc_fill_size,
                             order.trade_id.empty() ? std::string() : std::format(", this fill {} at {}", optional(order.fill_size), optional(order.fill_price)));
            }
        }

        void operator()(const api::AccountUpdate& update) const {
            for (const auto& account: update.data) {
                std::println("account equity {}, frozen in orders {}", optional(account.total_equity), optional(account.order_frozen));
                for (const auto& balance: account.details) {
                    std::println("  {} cash {}, available {}, equity {}", balance.ccy, optional(balance.cash_balance), optional(balance.available_balance),
                                 optional(balance.equity));
                }
            }
        }

        void operator()(const api::PositionUpdate& update) const {
            for (const auto& position: update.data) {
                std::println("position {} {} {} at {}, unrealised {}", position.inst_id, to_string(position.pos_side), position.pos,
                             optional(position.avg_price), optional(position.upl));
            }
        }

    private:
        // A field, or "-" when it is absent.
        template<typename T>
        static std::string optional(const std::optional<T>& field) {
            return field ? std::format("{}", *field) : std::string("-");
        }
    };

    // Every channel of `inst_id`, as "<channel>:<inst_id>": its best bid and ask, its book, its
    // ticker, its trades and its one-minute candles, and a swap's funding rate.
    std::vector<std::string> channels_of(const std::string_view inst_id) {
        std::vector<std::string> out;
        for (const std::string_view channel: {"bbo-tbt", "books", "tickers", "trades-all", "candle1m"}) {
            out.push_back(std::format("{}:{}", channel, inst_id));
        }
        if (inst_id.ends_with("-SWAP")) {
            out.push_back(std::format("funding-rate:{}", inst_id));
        }
        return out;
    }

    // Which stream OKX serves `channel` on.
    StreamKind kind_of(const std::string_view channel) {
        return channel == "trades-all" || channel.starts_with("candle") ? StreamKind::Business : StreamKind::Public;
    }

    // A stream, with the parser of what it receives.
    struct Stream final {
        Stream(const scoof::io::IOContext& context, const StreamKind kind, const bool demo):
            connection(context, kind == StreamKind::Public ? scoof::adapter::okx::public_stream_endpoint(demo) : scoof::adapter::okx::business_stream_endpoint(demo),
                       scoof::adapter::okx::stream_protocol(), {
                           .on_connected = [kind] { std::println("{} stream connected", kind); },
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

        scoof::adapter::StreamConnection connection;
        api::WSParser parser;
    };
}

int main(const int argc, char** argv) {
    std::chrono::seconds duration{0};
    bool demo = false;
    std::vector<std::string> channels;
    for (int i = 1; i < argc; ++i) {
        const std::string_view arg = argv[i];
        if (arg == "--seconds" && i + 1 < argc) {
            duration = std::chrono::seconds(std::stol(argv[++i]));
        } else if (arg == "--demo") {
            demo = true;
        } else if (arg.contains(':')) {
            channels.emplace_back(arg);
        } else if (!arg.starts_with("--")) {
            std::ranges::move(channels_of(arg), std::back_inserter(channels)); // an inst_id
        } else {
            std::println(stderr, "usage: okx_stream [--seconds N] [--demo] [inst_id | channel:inst_id ...]");
            return 2;
        }
    }
    if (channels.empty()) {
        channels = channels_of("BTC-USDT-SWAP");
    }

    // Each stream made only if one of its channels is asked for.
    const scoof::io::IOContext context;
    std::array<std::unique_ptr<Stream>, 2> streams;
    for (const auto& named: channels) {
        const std::string_view channel = std::string_view(named).substr(0, named.find(':'));
        auto& stream = streams[static_cast<std::size_t>(kind_of(channel))];
        if (!stream) {
            stream = std::make_unique<Stream>(context, kind_of(channel), demo);
        }
        stream->connection.subscribe(named); // "<channel>:<inst_id>", as scoof::adapter::okx::topic() writes it
    }
    for (const auto& stream: streams) {
        if (stream) {
            stream->connection.start();
        }
    }

    // Ctrl+C, or a termination request, closes the connections and ends the loop.
    const auto shutdown = [&] {
        for (const auto& stream: streams) {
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
