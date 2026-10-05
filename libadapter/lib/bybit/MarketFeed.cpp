#include "MarketFeed.h"

#include <random>
#include <span>
#include <string>
#include <utility>
#include <variant>

#include "bybit/Streams.h"
#include "bybit/Symbology.h"
#include "bybit/details/HistoryLoader.h"
#include "bybit/details/Level1Book.h"
#include "bybit/details/MarketConverter.h"
#include "bybit/parser/WSParser.h"
#include "common/StreamConnection.h"

namespace scoof::adapter::bybit {
    namespace {
        constexpr std::string_view QUOTES = "orderbook.1.";
        constexpr std::string_view TRADES = "publicTrade.";
        constexpr std::string_view KLINES = "kline.";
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
        std::unordered_map<std::string, details::Level1Book> books; // by symbol
    };

    MarketFeed::MarketFeed(const io::IOContext& context, RestFetch fetch, Instruments& instruments, Currencies& currencies, MarketFeedConfig config, MarketFeedCallbacks callbacks):
        _context(context),
        _instruments(instruments),
        _config(std::move(config)),
        _callbacks(std::move(callbacks)),
        _loader(fetch, instruments, currencies),
        _history(std::make_unique<details::HistoryLoader>(std::move(fetch), instruments, [this] { return now(); })),
        _load_backoff(_config.instrument_retry, _config.stream.seed.value_or(std::random_device{}())) {}

    MarketFeed::~MarketFeed() = default;

    void MarketFeed::start() {
        if (_started) {
            return;
        }
        _started = true;
        if (_ready) {
            for (const auto& stream: _streams) {
                if (stream) {
                    stream->connection.start();
                }
            }
            return;
        }
        _load_backoff.reset();
        load_instruments();
    }

    void MarketFeed::stop() {
        _started = false;
        _load_retry.cancel();
        for (const auto& stream: _streams) {
            if (stream) {
                stream->connection.stop();
            }
        }
    }

    void MarketFeed::reset() {
        stop();
        _history->cancel();
        for (auto& stream: _streams) {
            stream.reset();
        }
        _bars_by_topic.clear(); // the bar types themselves stay: bars made of them may still live
    }

    void MarketFeed::load_instruments() {
        if (_loader.loading()) {
            return;
        }
        _loader.load(_config.categories, [this](const std::expected<InstrumentLoadSummary, InstrumentLoadError>& outcome) {
            if (!outcome) {
                if (!_started) {
                    return; // tried again on the next start()
                }
                if (_callbacks.on_instrument_error) {
                    _callbacks.on_instrument_error(outcome.error());
                }
                _load_retry = _context.after(_load_backoff.next(), [this] { load_instruments(); });
                return;
            }
            // Ready even when stopped meanwhile: the registries have the instruments, so the
            // next start() need not load them again, and history requests need not wait for it.
            _ready = true;
            _history->ready();
            if (_started) {
                for (const auto& stream: _streams) {
                    if (stream) {
                        stream->connection.start();
                    }
                }
            }
        });
    }

    MarketFeed::Stream& MarketFeed::stream(const api::Category category) {
        auto& slot = _streams[static_cast<std::size_t>(category)];
        if (!slot) {
            slot = std::make_unique<Stream>(*this, category);
            if (_started && _ready) {
                slot->connection.start();
            }
        }
        return *slot;
    }

    bool MarketFeed::change(const std::string_view instrument_id, const std::string_view topic_prefix, const bool subscribe) {
        const auto id = InstrumentId::from(instrument_id);
        const auto symbol = id ? bybit_symbol(*id) : std::nullopt;
        if (!symbol || symbol->category == api::Category::Option) {
            return false;
        }
        const std::string topic = std::string(topic_prefix) + std::string(symbol->symbol);
        if (subscribe) {
            stream(symbol->category).connection.subscribe(topic);
            return true;
        }
        // A stream never made has nothing to unsubscribe from; making it would connect it.
        const auto& target = _streams[static_cast<std::size_t>(symbol->category)];
        if (target) {
            target->connection.unsubscribe(topic);
            // The book goes with the last of its quotes' subscriptions: not with the trades, nor
            // while another subscription keeps the quotes.
            if (topic_prefix == QUOTES && !target->connection.subscribed(topic)) {
                target->books.erase(std::string(symbol->symbol));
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

    std::optional<MarketFeed::KlineBars> MarketFeed::kline_bars(const std::string_view bar_type) {
        if (const auto known = _bar_type_by_key.find(std::string(bar_type)); known != _bar_type_by_key.end()) {
            const BarType& type = *known->second;
            return KlineBars{.type = &type, .symbol = *bybit_symbol(type.instrument_id()), .interval = *kline_interval(type.spec())};
        }
        const auto parsed = BarType::from(bar_type);
        if (!parsed || parsed->source() != AggregationSource::External) {
            return std::nullopt;
        }
        const auto symbol = bybit_symbol(parsed->instrument_id());
        const auto interval = kline_interval(parsed->spec());
        if (!symbol || symbol->category == api::Category::Option || !interval) {
            return std::nullopt;
        }
        const BarType& type = _bar_types.emplace_back(*parsed);
        _bar_type_by_key.emplace(std::string(bar_type), &type);
        return KlineBars{.type = &type, .symbol = *bybit_symbol(type.instrument_id()), .interval = *interval};
    }

    bool MarketFeed::subscribe_bars(const std::string_view bar_type) {
        const auto bars = kline_bars(bar_type);
        if (!bars) {
            return false;
        }
        const std::string topic = std::string(KLINES) + std::string(to_string(bars->interval)) + "." + std::string(bars->symbol.symbol);
        ++_bars_by_topic[topic][bars->type];
        stream(bars->symbol.category).connection.subscribe(topic);
        return true;
    }

    bool MarketFeed::request_bars(const std::string_view bar_type, const HistoryQuery query, HistoryDone<Bar> done) {
        const auto bars = kline_bars(bar_type);
        if (!bars) {
            return false;
        }
        _history->bars(bars->symbol.category, std::string(bars->symbol.symbol), bars->interval, *bars->type, query, std::move(done));
        return true;
    }

    bool MarketFeed::request_trades(const std::string_view instrument_id, const HistoryQuery query, HistoryDone<TradeTick> done) {
        const auto id = InstrumentId::from(instrument_id);
        const auto symbol = id ? bybit_symbol(*id) : std::nullopt;
        if (!symbol || symbol->category == api::Category::Option) {
            return false;
        }
        _history->trades(symbol->category, std::string(symbol->symbol), query, std::move(done));
        return true;
    }

    bool MarketFeed::unsubscribe_bars(const std::string_view bar_type) {
        const auto known = _bar_type_by_key.find(std::string(bar_type));
        if (known == _bar_type_by_key.end()) {
            return false;
        }
        const BarType& type = *known->second;
        const auto symbol = bybit_symbol(type.instrument_id());
        const auto interval = kline_interval(type.spec());
        const std::string topic = std::string(KLINES) + std::string(to_string(*interval)) + "." + std::string(symbol->symbol);
        const auto by_topic = _bars_by_topic.find(topic);
        if (by_topic == _bars_by_topic.end()) {
            return false;
        }
        const auto count = by_topic->second.find(&type);
        if (count == by_topic->second.end()) {
            return false;
        }
        if (--count->second == 0) {
            by_topic->second.erase(count);
            if (by_topic->second.empty()) {
                _bars_by_topic.erase(by_topic);
            }
        }
        // Subscribed, so its stream was made.
        _streams[static_cast<std::size_t>(symbol->category)]->connection.unsubscribe(topic);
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
            const auto quote = instrument ? details::to_quote(*instrument, *book.bid(), *book.ask(), ts_event, now()) : std::nullopt;
            if (!quote) {
                ++_stats.unconvertible;
                return;
            }
            ++_stats.quotes;
            if (_callbacks.on_quote) {
                _callbacks.on_quote(*quote);
            }
        } else if (const auto* trades = std::get_if<api::PublicTrades>(&*message)) {
            const auto ts_init = now();
            for (const auto& trade: trades->trades) {
                const InstrumentSpec* instrument = spec(trade.symbol);
                const auto tick = instrument ? details::to_trade(*instrument, trade, ts_init) : std::nullopt;
                if (!tick) {
                    ++_stats.unconvertible;
                    continue;
                }
                ++_stats.trades;
                if (_callbacks.on_trade) {
                    _callbacks.on_trade(*tick);
                }
            }
        } else if (const auto* klines = std::get_if<api::KlineUpdate>(&*message)) {
            const std::string topic = std::string(KLINES) + std::string(to_string(klines->interval)) + "." + klines->symbol;
            const auto subscribed = _bars_by_topic.find(topic);
            if (subscribed == _bars_by_topic.end()) {
                return;
            }
            const InstrumentSpec* instrument = spec(klines->symbol);
            const auto ts_init = now();
            for (const auto& kline: klines->klines) {
                if (!kline.confirm) {
                    continue; // still open: the bar is made when it closes
                }
                for (const auto& [type, count]: subscribed->second) {
                    const auto bar = instrument ? details::to_bar(*instrument, *type, kline, ts_init) : std::nullopt;
                    if (!bar) {
                        ++_stats.unconvertible;
                        continue;
                    }
                    ++_stats.bars;
                    if (_callbacks.on_bar) {
                        _callbacks.on_bar(*bar);
                    }
                }
            }
        }
    }

    std::chrono::milliseconds MarketFeed::now() const {
        if (_config.clock) {
            return _config.clock();
        }
        return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch());
    }
}
