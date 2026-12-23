#include "adapter/binance/feed/MarketFeed.h"

#include <optional>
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
#include "adapter/common/details/MarketStream.h"
#include "tools/OneOf.h"
#include "tools/Overloaded.h"
#include "connect/io/Timer.h"
#include "tools/str/CStringMap.h"

namespace scoof::adapter::binance {
    namespace {
        // The symbol of `instrument_id`, a view of it; nothing for a key that is not a Binance
        // USDⓈ-M instrument.
        [[nodiscard]]
        std::optional<std::string_view> symbol_of(const std::optional<InstrumentId>& id) noexcept {
            return id ? binance_symbol(*id) : std::nullopt;
        }

        // Not of a temporary, which would be gone before the symbol viewing it is read.
        std::optional<std::string_view> symbol_of(std::optional<InstrumentId>&& id) = delete;

        bool served(const BarType& type) noexcept {
            return binance_symbol(type.instrument_id()) && kline_interval(type.spec());
        }

        [[nodiscard]]
        std::string_view route_name(const MarketRoute route) noexcept {
            return route == MarketRoute::Public ? "public" : "market";
        }

        // The book a depth request was answered with; nothing for a failure to reach Binance, an
        // answer of another status than 200, one that does not parse, or Binance's refusal.
        [[nodiscard]]
        std::optional<api::BookSnapshot> book_snapshot(const https::HttpsResult& result) {
            if (!result || result->status != 200) {
                return std::nullopt;
            }
            api::RestParser parser;
            auto parsed = parser.depth(result->body);
            if (!parsed || !parsed->ok()) {
                return std::nullopt;
            }
            return std::move(parsed->result);
        }
    }

    // A book subscribe_book() keeps: whether its changes follow on, and its snapshot's fetch.
    struct MarketFeed::DepthBook final {
        adapter::details::DiffBookSync<api::DepthUpdate> sync;
        std::uint64_t fetch = 0; // the number of its snapshot's last fetch, whose answer it takes
        io::Timer retry;         // before the next fetch, after one failed
    };

    // One route's stream, with what is kept of its books and funding.
    struct details::FeedStream final: adapter::details::MarketStream {
        FeedStream(MarketFeed& owner, const MarketRoute route):
            MarketStream(owner._context, route_name(route),
                         owner._config.endpoint ? owner._config.endpoint(route) : market_stream_endpoint(route, owner._config.environment),
                         market_stream_protocol(), owner._config.stream, owner.stream_owner(owner._config.clock), {
                             // What the old connection sent may have changed since: the books
                             // start again from a snapshot, and the rates are passed on again.
                             .on_connected = [this] {
                                 for (auto& [symbol, book]: depth_books) {
                                     book.sync.lose();
                                 }
                                 funding.clear();
                             },
                             .on_message = [this, &owner](const std::string_view frame) { owner.on_message(*this, frame); },
                         }),
            route(route) {}

        MarketRoute route;
        api::WSParser parser;
        CStringMap<MarketFeed::DepthBook> depth_books; // subscribe_book()'s, by symbol as Binance writes it
        adapter::details::FundingChanges funding;      // the rates passed on
    };

    MarketFeed::MarketFeed(const io::IOContext& context, RestFetch fetch, Instruments& instruments, Currencies& currencies, MarketFeedConfig config, MarketFeedCallbacks callbacks):
        MarketFeedBase(context, std::move(callbacks), config.instrument_retry, config.stream.seed.value_or(std::random_device{}()),
                       std::make_unique<details::HistoryLoader>(fetch, instruments, config.clock),
                       [this](auto done) { _loader.load(std::move(done)); }),
        _fetch(fetch),
        _instruments(instruments),
        _config(std::move(config)),
        _loader(std::move(fetch), instruments, currencies) {}

    MarketFeed::~MarketFeed() = default;

    void MarketFeed::start() {
        start_feed();
    }

    void MarketFeed::stop() {
        stop_feed();
    }

    void MarketFeed::reset() {
        reset_feed();
    }

    MarketFeed::Stream& MarketFeed::stream(const MarketRoute route) {
        return stream_in(static_cast<std::size_t>(route), [&] { return std::make_unique<Stream>(*this, route); });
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
        if (Stream* target = find_stream(static_cast<std::size_t>(route))) {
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
            target.depth_books.try_emplace(CString<>(*symbol));
            target.connection.subscribe(topic);
            target.outage.track(topic, FeedData::Book, id->value());
            return true;
        }
        if (Stream* target = find_stream(static_cast<std::size_t>(MarketRoute::Public))) {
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
        return KlineBars{.type = type, .symbol = *symbol, .interval = *interval, .stream = api::kline_stream(*symbol, *interval)};
    }

    bool MarketFeed::subscribe_bars(const std::string_view bar_type) {
        const auto bars = kline_bars(_bars.intern(bar_type, served));
        if (!bars) {
            return false;
        }
        MarketFeedBase::subscribe_bars(stream(MarketRoute::Market), bars->stream, *bars->type, bar_type);
        return true;
    }

    bool MarketFeed::unsubscribe_bars(const std::string_view bar_type) {
        const auto bars = kline_bars(_bars.find(bar_type));
        return bars && MarketFeedBase::unsubscribe_bars(static_cast<std::size_t>(MarketRoute::Market), bars->stream, *bars->type);
    }

    bool MarketFeed::request_bars(const std::string_view bar_type, const HistoryQuery query, HistoryDone<Bar> done) {
        const auto bars = kline_bars(_bars.intern(bar_type, served));
        if (!bars) {
            return false;
        }
        _history->bars(std::string(bars->symbol), bars->interval, *bars->type, query, std::move(done));
        return true;
    }

    bool MarketFeed::request_trades(const std::string_view instrument_id, const HistoryQuery query, HistoryDone<TradeTick> done) {
        const auto id = InstrumentId::from(instrument_id);
        const auto symbol = symbol_of(id);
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
        std::visit(Overloaded{
            [&](const api::StreamResponse& response) {
                if (response.code) {
                    ++_stats.rejected;
                }
            },
            [&](const api::BookTicker& ticker) {
                const InstrumentSpec* instrument = loaded(ticker.symbol);
                adapter::details::deliver(instrument ? details::to_quote(*instrument, ticker, ts_local) : std::nullopt, _callbacks.on_quote, _stats.quotes, _stats);
            },
            [&](const api::DepthUpdate& update) {
                on_depth(stream, update, ts_local);
            },
            [&](const api::AggTrade& trade) {
                const InstrumentSpec* instrument = loaded(trade.symbol);
                adapter::details::deliver(instrument ? details::to_trade(*instrument, trade, ts_local) : std::nullopt, _callbacks.on_trade, _stats.trades, _stats);
            },
            [&](const api::MarkPrice& mark) {
                on_mark_price(stream, mark, ts_local);
            },
            [&](const api::ForceOrder& order) {
                const InstrumentSpec* instrument = loaded(order.symbol);
                adapter::details::deliver(instrument ? details::to_liquidation(*instrument, order, ts_local) : std::nullopt, _callbacks.on_liquidation,
                                          _stats.liquidations, _stats);
            },
            [&](const api::KlineUpdate& klines) {
                if (!klines.kline.closed) {
                    return; // still open: the bar is made when it closes
                }
                const auto* subscribed = _bars.subscribed(api::kline_stream(klines.symbol, klines.kline.interval));
                if (subscribed == nullptr) {
                    return;
                }
                const InstrumentSpec* instrument = loaded(klines.symbol);
                for (const auto& [type, count]: *subscribed) {
                    adapter::details::deliver(instrument ? details::to_bar(*instrument, *type, klines.kline, ts_local) : std::nullopt, _callbacks.on_bar,
                                              _stats.bars, _stats);
                }
            },
            // The user data stream's, which PrivateFeed reads.
            [](const OneOf<api::OrderUpdate, api::AccountUpdate, api::ListenKeyExpired, api::OtherEvent> auto&) {},
        }, *message);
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

    void MarketFeed::fetch_snapshot(const CString<>& symbol, DepthBook& book) {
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

    void MarketFeed::on_snapshot(const CString<>& symbol, const std::uint64_t fetch, const https::HttpsResult& result) {
        Stream* stream = find_stream(static_cast<std::size_t>(MarketRoute::Public));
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
        const auto levels = book_snapshot(result);
        if (!levels) {
            // Asked for again after a while, as Binance may be limiting the requests. The timer
            // is the book's, so goes with it: the book is there when it fires.
            book.retry = _context.after(_config.snapshot_retry, [this, &book, symbol] {
                book.sync.fetch_failed();
                if (book.sync.needs_snapshot()) {
                    fetch_snapshot(symbol, book);
                }
            });
            return;
        }

        auto after = book.sync.snapshot(levels->last_update_id);
        if (!after) {
            ++_stats.book_resyncs; // too old for the changes kept: another is fetched with the next
            return;
        }
        const InstrumentSpec* instrument = loaded(symbol);
        const auto ts_local = adapter::now(_config.clock);
        const auto deltas = instrument ? adapter::details::to_book_deltas(*instrument, levels->bids, levels->asks, true, levels->last_update_id, levels->time,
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
