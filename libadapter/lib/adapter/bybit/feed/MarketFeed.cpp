#include "adapter/bybit/feed/MarketFeed.h"

#include <random>
#include <utility>
#include <variant>

#include "adapter/bybit/details/FundingTicker.h"
#include "adapter/bybit/details/HistoryLoader.h"
#include "adapter/bybit/details/Level1Book.h"
#include "adapter/bybit/details/MarketConverter.h"
#include "adapter/bybit/feed/Streams.h"
#include "adapter/bybit/protocol/Topics.h"
#include "adapter/bybit/protocol/parser/WSParser.h"
#include "adapter/common/details/BookUpdates.h"
#include "adapter/common/details/Decimals.h"
#include "adapter/common/details/FeedDelivery.h"
#include "adapter/common/details/FundingChanges.h"
#include "adapter/common/details/StreamOutage.h"
#include "adapter/common/details/StringHash.h"
#include "adapter/common/stream/StreamConnection.h"

namespace scoof::adapter::bybit {
    namespace {
        constexpr std::string_view QUOTES = "orderbook.1.";
        constexpr std::string_view TRADES = "publicTrade.";
        constexpr std::string_view TICKERS = "tickers.";
        constexpr std::string_view LIQUIDATIONS = "allLiquidation.";

        // The symbol of `id`, of a category the feed serves; nothing for an id of another venue,
        // or an option. It views `id`.
        [[nodiscard]]
        std::optional<BybitSymbol> served_symbol(const InstrumentId& id) noexcept {
            const auto symbol = bybit_symbol(id);
            return symbol && symbol->category != api::Category::Option ? symbol : std::nullopt;
        }

        // Whether `instrument_id` is of a contract the feed serves: linear or inverse, not spot.
        bool contract_of(const std::string_view instrument_id) noexcept {
            const auto id = InstrumentId::from(instrument_id);
            const auto symbol = id ? served_symbol(*id) : std::nullopt;
            return symbol && symbol->category != api::Category::Spot;
        }

        bool served(const BarType& type) noexcept {
            return served_symbol(type.instrument_id()) && kline_interval(type.spec());
        }

        // The depths of book Bybit serves for every category but options, past the quotes' 1.
        bool book_depth_served(const unsigned depth) noexcept {
            return depth == 50 || depth == 200 || depth == 1000;
        }

        // Whether `response` refuses a subscribe for a topic Bybit has not: "error:handler not
        // found,topic:..." on contract streams, "Invalid symbol :[...]" on spot. Bybit refuses
        // the whole request, and names only one such topic.
        bool unknown_topic(const api::OpResponse& response) noexcept {
            return !response.success && response.op == "subscribe"
                && (response.ret_msg.contains("handler not found") || response.ret_msg.contains("Invalid symbol"));
        }
    }

    // One category's public stream, with what is kept of its books.
    struct MarketFeed::Stream final {
        Stream(MarketFeed& owner, const api::Category category):
            category(category),
            outage(to_string(category)),
            connection(owner._context, owner._config.endpoint ? owner._config.endpoint(category) : public_stream_endpoint(category, owner._config.environment),
                       public_stream_protocol(), {
                           // A new connection's first pushes are snapshots: the old books are stale.
                           .on_connected = [this, &owner] {
                               for (auto& [symbol, book]: books) {
                                   book.clear();
                               }
                               tickers.clear();
                               funding.clear(); // what the old connection passed on may have changed since
                               for (auto& [symbol, sync]: depth_books) {
                                   sync.lose();
                               }
                               outage.connected(adapter::now(owner._config.clock).since_epoch(), owner._callbacks.on_reconnected);
                           },
                           .on_message = [this, &owner](const std::string_view frame) { owner.on_message(*this, frame); },
                           .on_disconnected = [this, &owner](const ws::WSCloseInfo&, std::chrono::milliseconds) {
                               ++owner._stats.disconnects;
                               outage.disconnected(adapter::now(owner._config.clock).since_epoch(), connection, owner._bars, owner._callbacks.on_disconnected);
                           },
                           .on_refused = [&owner](const std::string_view topic) {
                               ++owner._stats.refused_topics;
                               if (owner._callbacks.on_refused) {
                                   owner._callbacks.on_refused(topic);
                               }
                           },
                       }, owner._config.stream) {}

        api::Category category;
        adapter::details::StreamOutage outage; // before the connection, whose callbacks use it
        StreamConnection connection;
        api::WSParser parser;
        adapter::details::StringMap<details::Level1Book> books;                // the quotes', by symbol
        adapter::details::StringMap<adapter::details::BookSync> depth_books; // subscribe_book()'s, by symbol
        adapter::details::StringMap<details::FundingTicker> tickers;         // subscribe_funding()'s, by symbol
        adapter::details::FundingChanges funding;                            // the rates passed on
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

    bool MarketFeed::change(const std::string_view instrument_id, const std::string_view topic_prefix, const FeedData data, const bool subscribe) {
        const auto id = InstrumentId::from(instrument_id);
        const auto symbol = id ? served_symbol(*id) : std::nullopt;
        if (!symbol) {
            return false;
        }
        const std::string topic = std::string(topic_prefix) + std::string(symbol->symbol);
        if (subscribe) {
            Stream& target = stream(symbol->category);
            // The quotes' book is kept from its subscription, so that a push of one no longer
            // subscribed to, sent before Bybit took the unsubscribe, keeps none.
            if (topic_prefix == QUOTES) {
                target.books.try_emplace(std::string(symbol->symbol));
            }
            target.connection.subscribe(topic);
            target.outage.track(topic, data, id->value());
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
            // Likewise the ticker with the last of its funding's, so that one subscribed to again
            // starts from its snapshot, and its rate is passed on again.
            if (topic_prefix == TICKERS && !target->connection.subscribed(topic)) {
                if (const auto ticker = target->tickers.find(symbol->symbol); ticker != target->tickers.end()) {
                    target->tickers.erase(ticker);
                }
                target->funding.forget(symbol->symbol);
            }
        }
        return true;
    }

    bool MarketFeed::subscribe_quotes(const std::string_view instrument_id) {
        return change(instrument_id, QUOTES, FeedData::Quotes, true);
    }

    bool MarketFeed::unsubscribe_quotes(const std::string_view instrument_id) {
        return change(instrument_id, QUOTES, FeedData::Quotes, false);
    }

    bool MarketFeed::change_book(const std::string_view instrument_id, const bool subscribe) {
        const auto id = InstrumentId::from(instrument_id);
        const auto symbol = id ? served_symbol(*id) : std::nullopt;
        if (!symbol || !book_depth_served(_config.book_depth)) {
            return false;
        }
        const std::string topic = api::orderbook_topic(_config.book_depth, symbol->symbol);
        if (subscribe) {
            Stream& target = stream(symbol->category);
            // A book subscribed to anew starts from a snapshot, even when an unsubscribe from it
            // has yet to go out, which the subscribe would only cancel.
            const bool fresh = target.depth_books.try_emplace(std::string(symbol->symbol)).second;
            target.connection.subscribe(topic);
            target.outage.track(topic, FeedData::Book, id->value());
            if (fresh) {
                target.connection.resubscribe(topic);
            }
            return true;
        }
        if (Stream* target = _streams.find(static_cast<std::size_t>(symbol->category))) {
            target->connection.unsubscribe(topic);
            if (!target->connection.subscribed(topic)) {
                if (const auto book = target->depth_books.find(symbol->symbol); book != target->depth_books.end()) {
                    target->depth_books.erase(book);
                }
            }
        }
        return true;
    }

    bool MarketFeed::subscribe_book(const std::string_view instrument_id) {
        return change_book(instrument_id, true);
    }

    bool MarketFeed::unsubscribe_book(const std::string_view instrument_id) {
        return change_book(instrument_id, false);
    }

    bool MarketFeed::subscribe_funding(const std::string_view instrument_id) {
        return contract_of(instrument_id) && change(instrument_id, TICKERS, FeedData::Funding, true);
    }

    bool MarketFeed::unsubscribe_funding(const std::string_view instrument_id) {
        return contract_of(instrument_id) && change(instrument_id, TICKERS, FeedData::Funding, false);
    }

    bool MarketFeed::subscribe_liquidations(const std::string_view instrument_id) {
        return contract_of(instrument_id) && change(instrument_id, LIQUIDATIONS, FeedData::Liquidations, true);
    }

    bool MarketFeed::unsubscribe_liquidations(const std::string_view instrument_id) {
        return contract_of(instrument_id) && change(instrument_id, LIQUIDATIONS, FeedData::Liquidations, false);
    }

    bool MarketFeed::subscribe_trades(const std::string_view instrument_id) {
        return change(instrument_id, TRADES, FeedData::Trades, true);
    }

    bool MarketFeed::unsubscribe_trades(const std::string_view instrument_id) {
        return change(instrument_id, TRADES, FeedData::Trades, false);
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
        Stream& target = stream(bars->symbol.category);
        target.connection.subscribe(bars->topic);
        target.outage.track(bars->topic, FeedData::Bars, bar_type);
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

        const auto spec = [&](const std::string_view symbol) { return loaded(stream.category, symbol); };
        const auto ts_local = adapter::now(_config.clock);

        if (const auto* response = std::get_if<api::OpResponse>(&*message)) {
            if (!response->success) {
                ++_stats.rejected;
            }
            if (unknown_topic(*response)) {
                stream.connection.refused(response->req_id);
            }
        } else if (const auto* update = std::get_if<api::OrderBookUpdate>(&*message)) {
            if (update->depth == 1) {
                on_quote_book(stream, *update, ts_local);
            } else if (update->depth == _config.book_depth) {
                on_depth_book(stream, *update, ts_local);
            }
        } else if (const auto* trades = std::get_if<api::PublicTrades>(&*message)) {
            for (const auto& trade: trades->trades) {
                const InstrumentSpec* instrument = spec(trade.symbol);
                adapter::details::deliver(instrument ? details::to_trade(*instrument, trade, ts_local) : std::nullopt, _callbacks.on_trade, _stats.trades, _stats);
            }
        } else if (const auto* ticker = std::get_if<api::Ticker>(&*message)) {
            on_ticker(stream, *ticker, ts_local);
        } else if (const auto* liquidations = std::get_if<api::Liquidations>(&*message)) {
            for (const auto& liquidation: liquidations->data) {
                const InstrumentSpec* instrument = spec(liquidation.symbol);
                adapter::details::deliver(instrument ? details::to_liquidation(*instrument, liquidation, ts_local) : std::nullopt, _callbacks.on_liquidation,
                                          _stats.liquidations, _stats);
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
                    adapter::details::deliver(instrument ? details::to_bar(*instrument, *type, kline, ts_local) : std::nullopt, _callbacks.on_bar, _stats.bars, _stats);
                }
            }
        }
    }

    void MarketFeed::on_quote_book(Stream& stream, const api::OrderBookUpdate& update, const LocalTime ts_local) {
        const auto found = stream.books.find(update.symbol);
        if (found == stream.books.end()) {
            return; // unsubscribed from meanwhile
        }
        auto& book = found->second;
        if (!book.apply(update) || !book.bid() || !book.ask()) {
            return; // nothing new, or a side empty, which a quote cannot show
        }
        const InstrumentSpec* instrument = loaded(stream.category, update.symbol);
        // The matching engine's time when Bybit sends it, else when the push was made.
        const auto ts_venue = update.cts.count() != 0 ? update.cts : update.ts;
        const auto quote = instrument ? details::to_quote(*instrument, *book.bid(), *book.ask(), ts_venue, ts_local) : std::nullopt;
        adapter::details::deliver(quote, _callbacks.on_quote, _stats.quotes, _stats);
    }

    void MarketFeed::on_depth_book(Stream& stream, const api::OrderBookUpdate& update, const LocalTime ts_local) {
        const auto found = stream.depth_books.find(update.symbol);
        if (found == stream.depth_books.end()) {
            return; // unsubscribed from meanwhile
        }
        // Bybit numbers each update of a book, from 1 again after a restart on its side, which
        // sends a snapshot.
        const bool snapshot = update.type == api::UpdateType::Snapshot;
        // A push is of one book: there is nothing after it to leave unapplied.
        static_cast<void>(adapter::details::apply_pushed_book(
            found->second, snapshot, std::nullopt, update.update_id,
            [&] {
                const InstrumentSpec* instrument = loaded(stream.category, update.symbol);
                // As of a quote: two stamps of the venue's, so that spot's are a little later in its pipeline.
                const auto ts_venue = update.cts.count() != 0 ? update.cts : update.ts;
                return instrument ? adapter::details::to_book_deltas(*instrument, update.bids, update.asks, snapshot, update.update_id, ts_venue, ts_local,
                                                                     adapter::details::quantity)
                                  : std::nullopt;
            },
            [&] { stream.connection.resubscribe(api::orderbook_topic(update.depth, update.symbol)); }, _callbacks.on_book, _stats));
    }

    void MarketFeed::on_ticker(Stream& stream, const api::Ticker& ticker, const LocalTime ts_local) {
        const auto found = stream.tickers.find(ticker.symbol);
        if (found == stream.tickers.end() && ticker.type != api::UpdateType::Snapshot) {
            return; // a delta of nothing kept: unsubscribed from meanwhile, or its snapshot missed
        }
        details::FundingTicker& kept = found != stream.tickers.end() ? found->second : stream.tickers[ticker.symbol];
        kept.apply(ticker);
        const auto funding_time = kept.funding_time();
        if (!kept.rate() || !funding_time || !stream.funding.changed(ticker.symbol, adapter::details::to_rate(*kept.rate()), *funding_time)) {
            return; // no funding, or none new: most pushes are of the prices
        }
        const InstrumentSpec* instrument = loaded(stream.category, ticker.symbol);
        const auto funding = instrument ? std::optional(details::to_funding(*instrument, *kept.rate(), *funding_time, kept.mark_price(), ticker.ts, ts_local)) : std::nullopt;
        adapter::details::deliver(funding, _callbacks.on_funding, _stats.funding_rates, _stats);
    }

    const InstrumentSpec* MarketFeed::loaded(const api::Category category, const std::string_view symbol) const {
        const auto id = instrument_id(category, symbol);
        const Instrument* instrument = id ? _instruments.find(*id) : nullptr;
        return instrument ? &spec_of(*instrument) : nullptr;
    }
}
