#include "MarketFeed.h"

#include <random>
#include <utility>
#include <variant>

#include "bybit/Streams.h"
#include "bybit/Topics.h"
#include "bybit/details/HistoryLoader.h"
#include "bybit/details/Level1Book.h"
#include "bybit/details/MarketConverter.h"
#include "bybit/parser/WSParser.h"
#include "common/StreamConnection.h"
#include "common/details/FeedDelivery.h"
#include "common/details/StringHash.h"

namespace scoof::adapter::bybit {
    namespace {
        constexpr std::string_view QUOTES = "orderbook.1.";
        constexpr std::string_view TRADES = "publicTrade.";

        // The symbol of `id`, of a category the feed serves; nothing for an id of another venue,
        // or an option. It views `id`.
        std::optional<BybitSymbol> served_symbol(const InstrumentId& id) noexcept {
            const auto symbol = bybit_symbol(id);
            return symbol && symbol->category != api::Category::Option ? symbol : std::nullopt;
        }

        bool served(const BarType& type) noexcept {
            return served_symbol(type.instrument_id()) && kline_interval(type.spec());
        }
    }

    // One category's public stream, with what is kept of its books.
    struct MarketFeed::Stream final {
        Stream(MarketFeed& owner, const api::Category category):
            category(category),
            connection(owner._context, owner._config.endpoint ? owner._config.endpoint(category) : public_stream_endpoint(category, owner._config.testnet),
                       public_stream_protocol(), {
                           // A new connection's first pushes are snapshots: the old books are stale.
                           .on_connected = [this] { books.clear(); },
                           .on_message = [this, &owner](const std::string_view frame) { owner.on_message(*this, frame); },
                           .on_disconnected = [&owner](const ws::WSCloseInfo&, std::chrono::milliseconds) { ++owner._stats.disconnects; },
                       }, owner._config.stream) {}

        api::Category category;
        StreamConnection connection;
        api::WSParser parser;
        adapter::details::StringMap<details::Level1Book> books; // by symbol
    };

    MarketFeed::MarketFeed(const io::IOContext& context, RestFetch fetch, Instruments& instruments, Currencies& currencies, MarketFeedConfig config, MarketFeedCallbacks callbacks):
        _context(context),
        _instruments(instruments),
        _config(std::move(config)),
        _callbacks(std::move(callbacks)),
        _loader(fetch, instruments, currencies),
        _history(std::make_unique<details::HistoryLoader>(std::move(fetch), instruments, _config.clock)),
        _startup(context, _config.instrument_retry, _config.stream.seed.value_or(std::random_device{}()), {
            .load = [this](auto done) { _loader.load(_config.categories, std::move(done)); },
            .on_error = [this](const InstrumentLoadError& error) {
                if (_callbacks.on_instrument_error) {
                    _callbacks.on_instrument_error(error);
                }
            },
            .on_ready = [this] { _history->ready(); },
            .connect = [this] { _streams.start(); },
        }) {}

    MarketFeed::~MarketFeed() = default;

    void MarketFeed::start() {
        _startup.start();
    }

    void MarketFeed::stop() {
        _startup.stop();
        _streams.stop();
    }

    void MarketFeed::reset() {
        stop();
        _history->cancel();
        _streams.clear();
        _bars.clear();
    }

    MarketFeed::Stream& MarketFeed::stream(const api::Category category) {
        return _streams.get(static_cast<std::size_t>(category), _startup.live(), [&] { return std::make_unique<Stream>(*this, category); });
    }

    bool MarketFeed::change(const std::string_view instrument_id, const std::string_view topic_prefix, const bool subscribe) {
        const auto id = InstrumentId::from(instrument_id);
        const auto symbol = id ? served_symbol(*id) : std::nullopt;
        if (!symbol) {
            return false;
        }
        const std::string topic = std::string(topic_prefix) + std::string(symbol->symbol);
        if (subscribe) {
            stream(symbol->category).connection.subscribe(topic);
            return true;
        }
        // A stream never made has nothing to unsubscribe from; making it would connect it.
        if (Stream* target = _streams.find(static_cast<std::size_t>(symbol->category))) {
            target->connection.unsubscribe(topic);
            // The book goes with the last of its quotes' subscriptions: not with the trades, nor
            // while another subscription keeps the quotes.
            if (topic_prefix == QUOTES && !target->connection.subscribed(topic)) {
                if (const auto book = target->books.find(symbol->symbol); book != target->books.end()) {
                    target->books.erase(book);
                }
            }
        }
        return true;
    }

    bool MarketFeed::subscribe_quotes(const std::string_view instrument_id) {
        return change(instrument_id, QUOTES, true);
    }

    bool MarketFeed::unsubscribe_quotes(const std::string_view instrument_id) {
        return change(instrument_id, QUOTES, false);
    }

    bool MarketFeed::subscribe_trades(const std::string_view instrument_id) {
        return change(instrument_id, TRADES, true);
    }

    bool MarketFeed::unsubscribe_trades(const std::string_view instrument_id) {
        return change(instrument_id, TRADES, false);
    }

    std::optional<MarketFeed::KlineBars> MarketFeed::kline_bars(const BarType* type) const {
        const auto symbol = type ? served_symbol(type->instrument_id()) : std::nullopt;
        const auto interval = type ? kline_interval(type->spec()) : std::nullopt;
        if (!symbol || !interval) {
            return std::nullopt;
        }
        return KlineBars{.type = type, .symbol = *symbol, .interval = *interval, .topic = api::kline_topic(*interval, symbol->symbol)};
    }

    bool MarketFeed::subscribe_bars(const std::string_view bar_type) {
        const auto bars = kline_bars(_bars.intern(bar_type, served));
        if (!bars) {
            return false;
        }
        _bars.subscribe(bars->topic, *bars->type);
        stream(bars->symbol.category).connection.subscribe(bars->topic);
        return true;
    }

    bool MarketFeed::unsubscribe_bars(const std::string_view bar_type) {
        const auto bars = kline_bars(_bars.find(bar_type));
        if (!bars || !_bars.unsubscribe(bars->topic, *bars->type)) {
            return false;
        }
        // Subscribed, so its stream was made.
        _streams.find(static_cast<std::size_t>(bars->symbol.category))->connection.unsubscribe(bars->topic);
        return true;
    }

    bool MarketFeed::request_bars(const std::string_view bar_type, const HistoryQuery query, HistoryDone<Bar> done) {
        const auto bars = kline_bars(_bars.intern(bar_type, served));
        if (!bars) {
            return false;
        }
        _history->bars(bars->symbol.category, std::string(bars->symbol.symbol), bars->interval, *bars->type, query, std::move(done));
        return true;
    }

    bool MarketFeed::request_trades(const std::string_view instrument_id, const HistoryQuery query, HistoryDone<TradeTick> done) {
        const auto id = InstrumentId::from(instrument_id);
        const auto symbol = id ? served_symbol(*id) : std::nullopt;
        if (!symbol) {
            return false;
        }
        _history->trades(symbol->category, std::string(symbol->symbol), query, std::move(done));
        return true;
    }

    void MarketFeed::on_message(Stream& stream, const std::string_view frame) {
        ++_stats.messages;
        auto message = stream.parser.parse(frame);
        if (!message) {
            ++_stats.unreadable;
            return;
        }

        // The spec of `symbol` in this stream's category; null if it is not loaded.
        const auto spec = [&](const std::string_view symbol) -> const InstrumentSpec* {
            const auto id = instrument_id(stream.category, symbol);
            const Instrument* instrument = id ? _instruments.find(*id) : nullptr;
            return instrument ? &spec_of(*instrument) : nullptr;
        };
        const auto ts_init = adapter::now(_config.clock);

        if (const auto* response = std::get_if<api::OpResponse>(&*message)) {
            if (!response->success) {
                ++_stats.rejected;
            }
        } else if (const auto* update = std::get_if<api::OrderBookUpdate>(&*message)) {
            auto& book = stream.books[update->symbol];
            if (!book.apply(*update) || !book.bid() || !book.ask()) {
                return; // nothing new, or a side empty, which a quote cannot show
            }
            const InstrumentSpec* instrument = spec(update->symbol);
            // The matching engine's time when Bybit sends it, else when the push was made.
            const auto ts_event = update->cts.count() != 0 ? update->cts : update->ts;
            const auto quote = instrument ? details::to_quote(*instrument, *book.bid(), *book.ask(), ts_event, ts_init) : std::nullopt;
            adapter::details::deliver(quote, _callbacks.on_quote, _stats.quotes, _stats);
        } else if (const auto* trades = std::get_if<api::PublicTrades>(&*message)) {
            for (const auto& trade: trades->trades) {
                const InstrumentSpec* instrument = spec(trade.symbol);
                adapter::details::deliver(instrument ? details::to_trade(*instrument, trade, ts_init) : std::nullopt, _callbacks.on_trade, _stats.trades, _stats);
            }
        } else if (const auto* klines = std::get_if<api::KlineUpdate>(&*message)) {
            const auto* subscribed = _bars.subscribed(api::kline_topic(klines->interval, klines->symbol));
            if (subscribed == nullptr) {
                return;
            }
            const InstrumentSpec* instrument = spec(klines->symbol);
            for (const auto& kline: klines->klines) {
                if (!kline.confirm) {
                    continue; // still open: the bar is made when it closes
                }
                for (const auto& [type, count]: *subscribed) {
                    adapter::details::deliver(instrument ? details::to_bar(*instrument, *type, kline, ts_init) : std::nullopt, _callbacks.on_bar, _stats.bars, _stats);
                }
            }
        }
    }
}
