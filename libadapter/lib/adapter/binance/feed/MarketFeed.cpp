#include "adapter/binance/feed/MarketFeed.h"

#include <format>
#include <random>
#include <utility>
#include <variant>
#include <vector>

#include "adapter/binance/details/HistoryLoader.h"
#include "adapter/binance/details/MarketConverter.h"
#include "adapter/binance/feed/Streams.h"
#include "adapter/binance/protocol/Endpoints.h"
#include "adapter/binance/protocol/StreamNames.h"
#include "adapter/binance/protocol/parser/RestParser.h"
#include "adapter/binance/protocol/parser/WSParser.h"
#include "adapter/common/details/BookUpdates.h"
#include "adapter/common/details/Decimals.h"
#include "adapter/common/details/DiffBookSync.h"
#include "adapter/common/details/FeedDelivery.h"
#include "adapter/common/details/FundingChanges.h"
#include "adapter/common/details/RestResponse.h"
#include "adapter/common/details/StreamOutage.h"
#include "adapter/common/details/StringHash.h"
#include "adapter/common/history/HistoryErrc.h"
#include "adapter/common/stream/StreamConnection.h"
#include "connect/io/Timer.h"

namespace scoof::adapter::binance {
    namespace {
        // The symbol of `instrument_id`, a view of it; nothing for a key that is not a Binance
        // USDⓈ-M instrument.
        [[nodiscard]]
        std::optional<std::string_view> symbol_of(const std::optional<InstrumentId>& id) noexcept {
            return id ? binance_symbol(*id) : std::nullopt;
        }

        bool served(const BarType& type) noexcept {
            return binance_symbol(type.instrument_id()) && kline_interval(type.spec());
        }

        [[nodiscard]]
        std::string_view route_name(const MarketRoute route) noexcept {
            return route == MarketRoute::Public ? "public" : "market";
        }
    }

    // A book subscribe_book() keeps: whether its changes follow on, and its snapshot's fetch.
    struct MarketFeed::DepthBook final {
        adapter::details::DiffBookSync<api::DepthUpdate> sync;
        std::uint64_t fetch = 0; // the number of its snapshot's last fetch, whose answer it takes
        io::Timer retry;         // before the next fetch, after one failed
    };

    // One route's stream, with what is kept of its books and funding.
    struct MarketFeed::Stream final {
        Stream(MarketFeed& owner, const MarketRoute route):
            route(route),
            outage(route_name(route)),
            connection(owner._context, owner._config.endpoint ? owner._config.endpoint(route) : market_stream_endpoint(route, owner._config.environment),
                       market_stream_protocol(), {
                           .on_connected = [this, &owner] {
                               // What the old connection sent may have changed since: the books
                               // start again from a snapshot, and the rates are passed on again.
                               for (auto& [symbol, book]: depth_books) {
                                   book.sync.lose();
                               }
                               funding.clear();
                               outage.connected(adapter::now(owner._config.clock).since_epoch(), owner._callbacks.on_reconnected);
                           },
                           .on_message = [this, &owner](const std::string_view frame) { owner.on_message(*this, frame); },
                           .on_disconnected = [this, &owner](const ws::WSCloseInfo&, std::chrono::milliseconds) {
                               ++owner._stats.disconnects;
                               outage.disconnected(adapter::now(owner._config.clock).since_epoch(), connection, owner._bars, owner._callbacks.on_disconnected);
                           },
                       }, owner._config.stream) {}

        MarketRoute route;
        adapter::details::StreamOutage outage; // before the connection, whose callbacks use it
        StreamConnection connection;
        api::WSParser parser;
        adapter::details::StringMap<DepthBook> depth_books; // subscribe_book()'s, by symbol as Binance writes it
        adapter::details::FundingChanges funding;           // the rates passed on
    };

    MarketFeed::MarketFeed(const io::IOContext& context, RestFetch fetch, Instruments& instruments, Currencies& currencies, MarketFeedConfig config, MarketFeedCallbacks callbacks):
        _context(context),
        _fetch(fetch),
        _instruments(instruments),
        _config(std::move(config)),
        _callbacks(std::move(callbacks)),
        _loader(fetch, instruments, currencies),
        _history(std::make_unique<details::HistoryLoader>(std::move(fetch), instruments, _config.clock)),
        _startup(context, _config.instrument_retry, _config.stream.seed.value_or(std::random_device{}()), {
            .load = [this](auto done) { _loader.load(std::move(done)); },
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

    MarketFeed::Stream& MarketFeed::stream(const MarketRoute route) {
        return _streams.get(static_cast<std::size_t>(route), _startup.live(), [&] { return std::make_unique<Stream>(*this, route); });
    }

    bool MarketFeed::change(const std::string_view instrument_id, const MarketRoute route, std::string (*stream_of)(std::string_view), const FeedData data,
                            const bool subscribe) {
        const auto id = InstrumentId::from(instrument_id);
        const auto symbol = symbol_of(id);
        if (!symbol) {
            return false;
        }
        const std::string topic = stream_of(*symbol);
        if (subscribe) {
            Stream& target = stream(route);
            target.connection.subscribe(topic);
            target.outage.track(topic, data, id->value());
            return true;
        }
        // A stream never made has nothing to unsubscribe from; making it would connect it.
        if (Stream* target = _streams.find(static_cast<std::size_t>(route))) {
            target->connection.unsubscribe(topic);
            // The rate goes with the last of the funding's subscriptions, so that one subscribed
            // to again is passed on again.
            if (data == FeedData::Funding && !target->connection.subscribed(topic)) {
                target->funding.forget(*symbol);
            }
        }
        return true;
    }

    bool MarketFeed::subscribe_quotes(const std::string_view instrument_id) {
        return change(instrument_id, MarketRoute::Public, api::book_ticker_stream, FeedData::Quotes, true);
    }

    bool MarketFeed::unsubscribe_quotes(const std::string_view instrument_id) {
        return change(instrument_id, MarketRoute::Public, api::book_ticker_stream, FeedData::Quotes, false);
    }

    bool MarketFeed::subscribe_trades(const std::string_view instrument_id) {
        return change(instrument_id, MarketRoute::Market, api::agg_trade_stream, FeedData::Trades, true);
    }

    bool MarketFeed::unsubscribe_trades(const std::string_view instrument_id) {
        return change(instrument_id, MarketRoute::Market, api::agg_trade_stream, FeedData::Trades, false);
    }

    bool MarketFeed::subscribe_funding(const std::string_view instrument_id) {
        return change(instrument_id, MarketRoute::Market, api::mark_price_stream, FeedData::Funding, true);
    }

    bool MarketFeed::unsubscribe_funding(const std::string_view instrument_id) {
        return change(instrument_id, MarketRoute::Market, api::mark_price_stream, FeedData::Funding, false);
    }

    bool MarketFeed::subscribe_liquidations(const std::string_view instrument_id) {
        return change(instrument_id, MarketRoute::Market, api::force_order_stream, FeedData::Liquidations, true);
    }

    bool MarketFeed::unsubscribe_liquidations(const std::string_view instrument_id) {
        return change(instrument_id, MarketRoute::Market, api::force_order_stream, FeedData::Liquidations, false);
    }

    bool MarketFeed::change_book(const std::string_view instrument_id, const bool subscribe) {
        const auto id = InstrumentId::from(instrument_id);
        const auto symbol = symbol_of(id);
        if (!symbol || !api::depth_limit_served(_config.book_depth)) {
            return false;
        }
        const std::string topic = api::depth_stream(*symbol);
        if (subscribe) {
            Stream& target = stream(MarketRoute::Public);
            // A book subscribed to anew starts unsynced, and fetches its snapshot once its
            // changes come.
            target.depth_books.try_emplace(std::string(*symbol));
            target.connection.subscribe(topic);
            target.outage.track(topic, FeedData::Book, id->value());
            return true;
        }
        if (Stream* target = _streams.find(static_cast<std::size_t>(MarketRoute::Public))) {
            target->connection.unsubscribe(topic);
            if (!target->connection.subscribed(topic)) {
                // Its fetch, if any, finds no book to answer.
                if (const auto book = target->depth_books.find(*symbol); book != target->depth_books.end()) {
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

    std::optional<MarketFeed::KlineBars> MarketFeed::kline_bars(const BarType* type) const {
        const auto symbol = type ? binance_symbol(type->instrument_id()) : std::nullopt;
        const auto interval = type ? kline_interval(type->spec()) : std::nullopt;
        if (!symbol || !interval) {
            return std::nullopt;
        }
        return KlineBars{.type = type, .symbol = *symbol, .stream = api::kline_stream(*symbol, *interval)};
    }

    bool MarketFeed::subscribe_bars(const std::string_view bar_type) {
        const auto bars = kline_bars(_bars.intern(bar_type, served));
        if (!bars) {
            return false;
        }
        _bars.subscribe(bars->stream, *bars->type);
        Stream& target = stream(MarketRoute::Market);
        target.connection.subscribe(bars->stream);
        target.outage.track(bars->stream, FeedData::Bars, bar_type);
        return true;
    }

    bool MarketFeed::unsubscribe_bars(const std::string_view bar_type) {
        const auto bars = kline_bars(_bars.find(bar_type));
        if (!bars || !_bars.unsubscribe(bars->stream, *bars->type)) {
            return false;
        }
        // Subscribed, so its stream was made.
        _streams.find(static_cast<std::size_t>(MarketRoute::Market))->connection.unsubscribe(bars->stream);
        return true;
    }

    bool MarketFeed::request_bars(const std::string_view bar_type, const HistoryQuery query, HistoryDone<Bar> done) {
        const BarType* type = _bars.intern(bar_type, served);
        const auto symbol = type ? binance_symbol(type->instrument_id()) : std::nullopt;
        const auto interval = type ? kline_interval(type->spec()) : std::nullopt;
        if (!symbol || !interval) {
            return false;
        }
        _history->bars(std::string(*symbol), *interval, *type, query, std::move(done));
        return true;
    }

    bool MarketFeed::request_trades(const std::string_view instrument_id, const HistoryQuery query, HistoryDone<TradeTick> done) {
        const auto symbol = symbol_of(InstrumentId::from(instrument_id));
        if (!symbol) {
            return false;
        }
        _history->trades(std::string(*symbol), query, std::move(done));
        return true;
    }

    void MarketFeed::on_message(Stream& stream, const std::string_view frame) {
        ++_stats.messages;
        auto message = stream.parser.parse(frame);
        if (!message) {
            ++_stats.unreadable;
            return;
        }

        const auto ts_local = adapter::now(_config.clock);
        if (const auto* response = std::get_if<api::StreamResponse>(&*message)) {
            if (response->code) {
                ++_stats.rejected;
            }
        } else if (const auto* ticker = std::get_if<api::BookTicker>(&*message)) {
            const InstrumentSpec* instrument = loaded(ticker->symbol);
            adapter::details::deliver(instrument ? details::to_quote(*instrument, *ticker, ts_local) : std::nullopt, _callbacks.on_quote, _stats.quotes, _stats);
        } else if (const auto* update = std::get_if<api::DepthUpdate>(&*message)) {
            on_depth(stream, *update, ts_local);
        } else if (const auto* trade = std::get_if<api::AggTrade>(&*message)) {
            const InstrumentSpec* instrument = loaded(trade->symbol);
            adapter::details::deliver(instrument ? details::to_trade(*instrument, *trade, ts_local) : std::nullopt, _callbacks.on_trade, _stats.trades, _stats);
        } else if (const auto* mark = std::get_if<api::MarkPrice>(&*message)) {
            on_mark_price(stream, *mark, ts_local);
        } else if (const auto* order = std::get_if<api::ForceOrder>(&*message)) {
            const InstrumentSpec* instrument = loaded(order->symbol);
            adapter::details::deliver(instrument ? details::to_liquidation(*instrument, *order, ts_local) : std::nullopt, _callbacks.on_liquidation,
                                      _stats.liquidations, _stats);
        } else if (const auto* klines = std::get_if<api::KlineUpdate>(&*message)) {
            if (!klines->kline.closed) {
                return; // still open: the bar is made when it closes
            }
            const auto* subscribed = _bars.subscribed(api::kline_stream(klines->symbol, klines->kline.interval));
            if (subscribed == nullptr) {
                return;
            }
            const InstrumentSpec* instrument = loaded(klines->symbol);
            for (const auto& [type, count]: *subscribed) {
                adapter::details::deliver(instrument ? details::to_bar(*instrument, *type, klines->kline, ts_local) : std::nullopt, _callbacks.on_bar,
                                          _stats.bars, _stats);
            }
        }
    }

    void MarketFeed::on_depth(Stream& stream, const api::DepthUpdate& update, const LocalTime ts_local) {
        const auto found = stream.depth_books.find(update.symbol);
        if (found == stream.depth_books.end()) {
            return; // unsubscribed from meanwhile
        }
        DepthBook& book = found->second;
        using Step = adapter::details::DiffBookSync<api::DepthUpdate>::Step;
        const adapter::details::DiffIds ids{.first = update.first_update_id, .last = update.final_update_id, .previous = update.previous_final_update_id};
        switch (book.sync.change(update, ids)) {
            case Step::apply:
                if (!deliver_change(update, ts_local)) {
                    book.sync.lose(); // the book misses this change, so starts again
                }
                return;
            case Step::stale:
                return;
            case Step::lost:
                ++_stats.book_resyncs;
                break;
            case Step::kept:
                break;
        }
        if (book.sync.needs_snapshot()) {
            fetch_snapshot(found->first, book);
        }
    }

    void MarketFeed::fetch_snapshot(const std::string& symbol, DepthBook& book) {
        book.sync.fetching();
        book.fetch = ++_snapshot_fetches;
        const std::weak_ptr<char> alive = _alive;
        _fetch(api::depth_target(symbol, _config.book_depth), [this, alive, symbol, fetch = book.fetch](const https::HttpsResult& result) {
            // Gone when the feed was destroyed meanwhile.
            if (!alive.expired()) {
                on_snapshot(symbol, fetch, result);
            }
        });
    }

    void MarketFeed::on_snapshot(const std::string& symbol, const std::uint64_t fetch, const https::HttpsResult& result) {
        Stream* stream = _streams.find(static_cast<std::size_t>(MarketRoute::Public));
        if (stream == nullptr) {
            return; // reset meanwhile
        }
        const auto found = stream->depth_books.find(symbol);
        if (found == stream->depth_books.end() || found->second.fetch != fetch) {
            return; // unsubscribed from meanwhile
        }
        DepthBook& book = found->second;

        // Binance's refusal of the request, or a failure to reach it, is not told: the book
        // only waits longer.
        const auto body = adapter::details::body_of<HistoryErrc>(result);
        api::RestParser parser;
        auto parsed = body ? std::optional(parser.depth(*body)) : std::nullopt;
        if (!parsed || !*parsed || !(*parsed)->ok()) {
            // Asked for again after a while, as Binance may be limiting the requests. The timer
            // is the book's, so goes with it.
            book.retry = _context.after(_config.snapshot_retry, [this, stream, symbol] {
                const auto again = stream->depth_books.find(symbol);
                again->second.sync.fetch_failed();
                if (again->second.sync.needs_snapshot()) {
                    fetch_snapshot(again->first, again->second);
                }
            });
            return;
        }

        const api::BookSnapshot& levels = (**parsed).result;
        auto after = book.sync.snapshot(levels.last_update_id);
        if (!after) {
            ++_stats.book_resyncs; // too old for the changes kept: another is fetched with the next
            return;
        }
        const InstrumentSpec* instrument = loaded(symbol);
        const auto ts_local = adapter::now(_config.clock);
        const auto deltas = instrument ? adapter::details::to_book_deltas(*instrument, levels.bids, levels.asks, true, levels.last_update_id, levels.time,
                                                                          ts_local, adapter::details::quantity)
                                       : std::nullopt;
        if (!deltas) {
            book.sync.lose();
        }
        adapter::details::deliver(deltas, _callbacks.on_book, _stats.books, _stats);
        if (!deltas) {
            return;
        }
        for (const api::DepthUpdate& update: *after) {
            if (!deliver_change(update, ts_local)) {
                book.sync.lose();
                return;
            }
        }
    }

    bool MarketFeed::deliver_change(const api::DepthUpdate& update, const LocalTime ts_local) {
        const InstrumentSpec* instrument = loaded(update.symbol);
        const auto deltas = instrument ? adapter::details::to_book_deltas(*instrument, update.bids, update.asks, false, update.final_update_id, update.time,
                                                                          ts_local, adapter::details::quantity)
                                       : std::nullopt;
        adapter::details::deliver(deltas, _callbacks.on_book, _stats.books, _stats);
        return deltas.has_value();
    }

    void MarketFeed::on_mark_price(Stream& stream, const api::MarkPrice& mark, const LocalTime ts_local) {
        if (!mark.funding_rate || !mark.next_funding_time
            || !stream.funding.changed(mark.symbol, adapter::details::to_rate(*mark.funding_rate), *mark.next_funding_time)) {
            return; // no funding, or none new: most pushes are of the price
        }
        const InstrumentSpec* instrument = loaded(mark.symbol);
        adapter::details::deliver(instrument ? details::to_funding(*instrument, mark, ts_local) : std::nullopt, _callbacks.on_funding, _stats.funding_rates, _stats);
    }

    const InstrumentSpec* MarketFeed::loaded(const std::string_view symbol) const {
        const auto id = instrument_id(symbol);
        const Instrument* instrument = id ? _instruments.find(*id) : nullptr;
        return instrument ? &spec_of(*instrument) : nullptr;
    }
}
