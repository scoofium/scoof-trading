#include "adapter/okx/feed/MarketFeed.h"

#include <algorithm>
#include <cstddef>
#include <optional>
#include <random>
#include <utility>
#include <variant>

#include "adapter/common/details/BookUpdates.h"
#include "adapter/common/details/Decimals.h"
#include "adapter/common/details/FeedDelivery.h"
#include "adapter/common/details/FundingChanges.h"
#include "adapter/common/details/StreamOutage.h"
#include "adapter/common/details/StringHash.h"
#include "adapter/common/stream/StreamConnection.h"
#include "adapter/okx/details/HistoryLoader.h"
#include "adapter/okx/details/MarketConverter.h"
#include "adapter/okx/feed/Streams.h"
#include "adapter/okx/instrument/ContractSizing.h"
#include "adapter/okx/instrument/Symbology.h"
#include "adapter/okx/protocol/Channels.h"
#include "adapter/okx/protocol/parser/WSParser.h"

namespace scoof::adapter::okx {
    namespace api = scoof::okx;

    namespace {
        constexpr std::string_view QUOTES = "bbo-tbt";
        constexpr std::string_view TRADES = "trades-all";
        constexpr std::string_view CANDLES = "candle";
        constexpr std::string_view FUNDING = "funding-rate";

        // The inst_id of `instrument_id` if it is a perpetual swap's, the only instruments with
        // funding; it views `instrument_id`.
        [[nodiscard]]
        std::optional<std::string_view> swap_of(const std::string_view instrument_id) {
            const auto id = InstrumentId::from(instrument_id);
            const auto inst = id ? okx::inst_id(*id) : std::nullopt;
            return inst && inst->ends_with("-SWAP") ? std::optional(instrument_id.substr(0, inst->size())) : std::nullopt;
        }

        // The type of instrument `inst_id` names, of those whose liquidations are followed: a
        // swap's ends in "-SWAP", a future's in its delivery day, as "BTC-USDT-251226". Nothing
        // for spot and margin, whose pushes may have no side, nor options, which are not modelled.
        [[nodiscard]]
        std::optional<api::InstType> liquidated_type(const std::string_view inst) noexcept {
            if (inst.ends_with("-SWAP")) {
                return api::InstType::Swap;
            }
            const auto dash = inst.rfind('-');
            const std::string_view day = dash == std::string_view::npos ? std::string_view() : inst.substr(dash + 1);
            const bool dated = day.size() == 6 && std::ranges::all_of(day, [](const char c) { return c >= '0' && c <= '9'; });
            // Base, quote and day: an option has its strike and kind after the day.
            return dated && std::ranges::count(inst, '-') == 2 ? std::optional(api::InstType::Futures) : std::nullopt;
        }

        std::string candle_channel(const std::string_view bar) {
            return std::string(CANDLES) + std::string(bar);
        }

        // OKX's code for a subscribe to a channel it has not, or of an instrument it does not
        // list: "wrong URL or channel:...,instId:... doesn't exist". It refuses only that one.
        constexpr int UNKNOWN_CHANNEL = 60018;

        bool served(const BarType& type) noexcept {
            return inst_id(type.instrument_id()) && candle_bar(type.spec());
        }
    }

    // One of OKX's streams, with where its books stand.
    struct MarketFeed::Stream final {
        Stream(MarketFeed& owner, const StreamKind kind):
            outage(to_string(kind)),
            connection(owner._context, owner._config.endpoint ? owner._config.endpoint(kind)
                                       : kind == StreamKind::Public ? public_stream_endpoint(owner._config.demo) : business_stream_endpoint(owner._config.demo),
                       stream_protocol(), {
                           // A new connection's first pushes are snapshots: the old books are stale.
                           .on_connected = [this, &owner] {
                               for (auto& [inst_id, sync]: books) {
                                   sync.lose();
                               }
                               funding.clear(); // what the old connection passed on may have changed since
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

        adapter::details::StreamOutage outage; // before the connection, whose callbacks use it
        StreamConnection connection;
        api::WSParser parser;
        adapter::details::StringMap<adapter::details::BookSync> books; // subscribe_book()'s, by inst_id
        adapter::details::FundingChanges funding;                      // the rates passed on
        adapter::details::StringMap<std::size_t> liquidated;           // subscribe_liquidations()' counts, by inst_id
    };

    MarketFeed::MarketFeed(const io::IOContext& context, RestFetch fetch, Instruments& instruments, Currencies& currencies, MarketFeedConfig config,
                           MarketFeedCallbacks callbacks):
        _context(context),
        _instruments(instruments),
        _config(std::move(config)),
        _callbacks(std::move(callbacks)),
        _loader(fetch, instruments, currencies),
        _history(std::make_unique<details::HistoryLoader>(std::move(fetch), instruments, _config.clock)),
        _startup(context, _config.instrument_retry, _config.stream.seed.value_or(std::random_device{}()), {
            .load = [this](auto done) { _loader.load(_config.inst_types, std::move(done)); },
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

    MarketFeed::Stream& MarketFeed::stream(const StreamKind kind) {
        return _streams.get(static_cast<std::size_t>(kind), _startup.live(), [&] { return std::make_unique<Stream>(*this, kind); });
    }

    bool MarketFeed::change(const std::string_view instrument_id, const std::string_view channel, const StreamKind kind, const FeedData data, const bool subscribe) {
        const auto id = InstrumentId::from(instrument_id);
        const auto inst = id ? okx::inst_id(*id) : std::nullopt;
        if (!inst) {
            return false;
        }
        const std::string named = topic(channel, *inst);
        if (subscribe) {
            Stream& target = stream(kind);
            target.connection.subscribe(named);
            target.outage.track(named, data, id->value());
        } else if (Stream* target = _streams.find(static_cast<std::size_t>(kind))) {
            // A stream never made has nothing to unsubscribe from; making it would connect it.
            target->connection.unsubscribe(named);
        }
        return true;
    }

    bool MarketFeed::subscribe_quotes(const std::string_view instrument_id) {
        return change(instrument_id, QUOTES, StreamKind::Public, FeedData::Quotes, true);
    }

    bool MarketFeed::unsubscribe_quotes(const std::string_view instrument_id) {
        return change(instrument_id, QUOTES, StreamKind::Public, FeedData::Quotes, false);
    }

    bool MarketFeed::change_book(const std::string_view instrument_id, const bool subscribe) {
        const auto id = InstrumentId::from(instrument_id);
        const auto inst = id ? okx::inst_id(*id) : std::nullopt;
        if (!inst || _config.book_depth == api::BookDepth::Bbo) {
            return false;
        }
        const std::string named = topic(to_string(_config.book_depth), *inst);
        if (subscribe) {
            Stream& target = stream(StreamKind::Public);
            // A book subscribed to anew starts from a snapshot, even when an unsubscribe from it
            // has yet to go out, which the subscribe would only cancel.
            const bool fresh = target.books.try_emplace(std::string(*inst)).second;
            target.connection.subscribe(named);
            target.outage.track(named, FeedData::Book, id->value());
            if (fresh) {
                target.connection.resubscribe(named);
            }
            return true;
        }
        if (Stream* target = _streams.find(static_cast<std::size_t>(StreamKind::Public))) {
            target->connection.unsubscribe(named);
            if (!target->connection.subscribed(named)) {
                if (const auto book = target->books.find(*inst); book != target->books.end()) {
                    target->books.erase(book);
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
        return swap_of(instrument_id) && change(instrument_id, FUNDING, StreamKind::Public, FeedData::Funding, true);
    }

    bool MarketFeed::unsubscribe_funding(const std::string_view instrument_id) {
        const auto inst = swap_of(instrument_id);
        if (!inst || !change(instrument_id, FUNDING, StreamKind::Public, FeedData::Funding, false)) {
            return false;
        }
        // One subscribed to again has its rate passed on again, as its first push.
        if (Stream* target = _streams.find(static_cast<std::size_t>(StreamKind::Public)); target != nullptr && !target->connection.subscribed(topic(FUNDING, *inst))) {
            target->funding.forget(*inst);
        }
        return true;
    }

    bool MarketFeed::change_liquidations(const std::string_view instrument_id, const bool subscribe) {
        const auto id = InstrumentId::from(instrument_id);
        const auto inst = id ? okx::inst_id(*id) : std::nullopt;
        const auto type = inst ? liquidated_type(*inst) : std::nullopt;
        if (!type) {
            return false;
        }
        const std::string named = topic(api::LIQUIDATION_ORDERS, to_string(*type));
        if (subscribe) {
            Stream& target = stream(StreamKind::Public);
            target.connection.subscribe(named);
            target.outage.track(named, FeedData::Liquidations, id->value());
            ++target.liquidated.try_emplace(std::string(*inst), 0).first->second;
            return true;
        }
        // A stream never made has nothing to unsubscribe from; making it would connect it.
        Stream* target = _streams.find(static_cast<std::size_t>(StreamKind::Public));
        if (target == nullptr) {
            return true;
        }
        const auto found = target->liquidated.find(*inst);
        if (found == target->liquidated.end()) {
            return true; // not subscribed to: nothing to end, and the type's other instruments keep theirs
        }
        target->connection.unsubscribe(named);
        if (--found->second == 0) {
            target->liquidated.erase(found);
            target->outage.untrack(named, id->value());
        }
        return true;
    }

    bool MarketFeed::subscribe_liquidations(const std::string_view instrument_id) {
        return change_liquidations(instrument_id, true);
    }

    bool MarketFeed::unsubscribe_liquidations(const std::string_view instrument_id) {
        return change_liquidations(instrument_id, false);
    }

    bool MarketFeed::subscribe_trades(const std::string_view instrument_id) {
        return change(instrument_id, TRADES, StreamKind::Business, FeedData::Trades, true);
    }

    bool MarketFeed::unsubscribe_trades(const std::string_view instrument_id) {
        return change(instrument_id, TRADES, StreamKind::Business, FeedData::Trades, false);
    }

    std::optional<MarketFeed::CandleBars> MarketFeed::candle_bars(const BarType* type) const {
        const auto inst = type ? okx::inst_id(type->instrument_id()) : std::nullopt;
        const auto bar = type ? candle_bar(type->spec()) : std::nullopt;
        if (!inst || !bar) {
            return std::nullopt;
        }
        return CandleBars{.type = type, .inst_id = *inst, .bar = *bar, .topic = topic(candle_channel(*bar), *inst)};
    }

    bool MarketFeed::subscribe_bars(const std::string_view bar_type) {
        const auto bars = candle_bars(_bars.intern(bar_type, served));
        if (!bars) {
            return false;
        }
        _bars.subscribe(bars->topic, *bars->type);
        Stream& target = stream(StreamKind::Business);
        target.connection.subscribe(bars->topic);
        target.outage.track(bars->topic, FeedData::Bars, bar_type);
        return true;
    }

    bool MarketFeed::unsubscribe_bars(const std::string_view bar_type) {
        const auto bars = candle_bars(_bars.find(bar_type));
        if (!bars || !_bars.unsubscribe(bars->topic, *bars->type)) {
            return false;
        }
        // Subscribed, so its stream was made.
        _streams.find(static_cast<std::size_t>(StreamKind::Business))->connection.unsubscribe(bars->topic);
        return true;
    }

    bool MarketFeed::request_bars(const std::string_view bar_type, const HistoryQuery query, HistoryDone<Bar> done) {
        const auto bars = candle_bars(_bars.intern(bar_type, served));
        if (!bars) {
            return false;
        }
        _history->bars(std::string(bars->inst_id), std::string(bars->bar), *bars->type, bars->type->spec().interval(), query, std::move(done));
        return true;
    }

    bool MarketFeed::request_trades(const std::string_view instrument_id, const HistoryQuery query, HistoryDone<TradeTick> done) {
        const auto id = InstrumentId::from(instrument_id);
        const auto inst = id ? okx::inst_id(*id) : std::nullopt;
        if (!inst) {
            return false;
        }
        _history->trades(std::string(*inst), query, std::move(done));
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

        if (const auto* event = std::get_if<api::Event>(&*message)) {
            if (!event->ok()) {
                ++_stats.rejected;
            }
            if (event->code == UNKNOWN_CHANNEL) {
                stream.connection.refused(event->id);
            }
        } else if (const auto* book = std::get_if<api::BookUpdate>(&*message)) {
            if (book->arg.channel == to_string(_config.book_depth)) {
                on_book(stream, *book, ts_local);
            }
            if (book->arg.channel != QUOTES) {
                return;
            }
            const Instrument* instrument = loaded(book->arg.inst_id);
            for (const auto& top: book->data) {
                const auto quote = instrument ? details::to_quote(*instrument, top, ts_local) : std::nullopt;
                adapter::details::deliver(quote, _callbacks.on_quote, _stats.quotes, _stats);
            }
        } else if (const auto* trades = std::get_if<api::TradeUpdate>(&*message)) {
            for (const auto& trade: trades->data) {
                const Instrument* instrument = loaded(trade.inst_id);
                adapter::details::deliver(instrument ? details::to_trade(*instrument, trade, ts_local) : std::nullopt, _callbacks.on_trade,
                                          _stats.trades, _stats);
            }
        } else if (const auto* funding = std::get_if<api::FundingRateUpdate>(&*message)) {
            for (const auto& rate: funding->data) {
                if (rate.funding_rate && !stream.funding.changed(rate.inst_id, adapter::details::to_rate(*rate.funding_rate), rate.funding_time)) {
                    continue; // as pushed last: OKX pushes it whether it changed or not
                }
                const Instrument* instrument = loaded(rate.inst_id);
                adapter::details::deliver(instrument ? details::to_funding(spec_of(*instrument), rate, ts_local) : std::nullopt, _callbacks.on_funding, _stats.funding_rates, _stats);
            }
        } else if (const auto* liquidations = std::get_if<api::LiquidationUpdate>(&*message)) {
            for (const auto& order: liquidations->data) {
                if (!stream.liquidated.contains(order.inst_id)) {
                    continue; // of another instrument of the type: the channel carries them all
                }
                const Instrument* instrument = loaded(order.inst_id);
                for (const auto& detail: order.details) {
                    adapter::details::deliver(instrument ? details::to_liquidation(*instrument, detail, ts_local) : std::nullopt, _callbacks.on_liquidation,
                                              _stats.liquidations, _stats);
                }
            }
        } else if (const auto* candles = std::get_if<api::CandleUpdate>(&*message)) {
            const auto* subscribed = _bars.subscribed(topic(candle_channel(candles->bar), candles->arg.inst_id));
            if (subscribed == nullptr) {
                return;
            }
            const Instrument* instrument = loaded(candles->arg.inst_id);
            for (const auto& candle: candles->data) {
                if (!candle.confirm) {
                    continue; // still open: the bar is made when it closes
                }
                for (const auto& [type, count]: *subscribed) {
                    const auto bar = instrument ? details::to_bar(*instrument, *type, candle, type->spec().interval(), ts_local)
                                                : std::nullopt;
                    adapter::details::deliver(bar, _callbacks.on_bar, _stats.bars, _stats);
                }
            }
        }
    }

    void MarketFeed::on_book(Stream& stream, const api::BookUpdate& update, const LocalTime ts_local) {
        const auto found = stream.books.find(update.arg.inst_id);
        if (found == stream.books.end()) {
            return; // unsubscribed from meanwhile
        }
        auto& sync = found->second;
        const Instrument* instrument = loaded(update.arg.inst_id);
        const auto size_of = [&](const InstrumentSpec&, const adapter::details::Decimal size) { return quantity_of(*instrument, size); };
        // "books5" numbers nothing, and sends only snapshots.
        const auto number = [](const std::optional<std::int64_t> id) { return id && *id >= 0 ? std::optional(static_cast<std::uint64_t>(*id)) : std::nullopt; };
        const bool snapshot = update.action == api::BookAction::Snapshot;
        for (const auto& book: update.data) {
            const auto sequence = number(book.seq_id).value_or(0);
            if (snapshot) {
                sync.snapshot(sequence);
            } else if (book.seq_id && book.seq_id == book.prev_seq_id) {
                continue; // nothing changed: OKX says the stream is still alive
            } else if (!sync.update(number(book.prev_seq_id), sequence)) {
                // One went missing, or OKX started its numbering over: ask for a snapshot, once;
                // until it comes, updates are dropped.
                if (sync.synced()) {
                    sync.lose();
                    ++_stats.book_resyncs;
                    stream.connection.resubscribe(topic(update.arg.channel, update.arg.inst_id));
                }
                return;
            }
            const auto deltas = instrument ? adapter::details::to_book_deltas(spec_of(*instrument), book.bids, book.asks, snapshot, sequence, book.ts, ts_local, size_of)
                                           : std::nullopt;
            if (!deltas) {
                sync.lose(); // the book misses this update, so waits for the next snapshot
            }
            adapter::details::deliver(deltas, _callbacks.on_book, _stats.books, _stats);
        }
    }

    const Instrument* MarketFeed::loaded(const std::string_view inst_id) const {
        const auto id = instrument_id(inst_id);
        return id ? _instruments.find(*id) : nullptr;
    }
}
