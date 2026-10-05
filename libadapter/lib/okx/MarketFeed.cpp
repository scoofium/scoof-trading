#include "MarketFeed.h"

#include <random>
#include <utility>
#include <variant>

#include "common/StreamConnection.h"
#include "okx/Streams.h"
#include "okx/Symbology.h"
#include "okx/details/HistoryLoader.h"
#include "okx/details/MarketConverter.h"
#include "okx/parser/WSParser.h"

namespace scoof::adapter::okx {
    namespace {
        constexpr std::string_view QUOTES = "bbo-tbt";
        constexpr std::string_view TRADES = "trades-all";
        constexpr std::string_view CANDLES = "candle";

        std::string candle_channel(const std::string_view bar) {
            return std::string(CANDLES) + std::string(bar);
        }
    }

    // One of OKX's streams.
    struct MarketFeed::Stream final {
        Stream(MarketFeed& owner, const StreamKind kind):
            connection(owner._context, owner._config.endpoint ? owner._config.endpoint(kind)
                                       : kind == StreamKind::Public ? public_stream_endpoint(owner._config.demo) : business_stream_endpoint(owner._config.demo),
                       stream_protocol(), {
                           .on_message = [this, &owner](const std::string_view frame) { owner.on_message(*this, frame); },
                           .on_disconnected = [&owner](const ws::WSCloseInfo&, std::chrono::milliseconds) { ++owner._stats.disconnects; },
                       }, owner._config.stream) {}

        StreamConnection connection;
        api::WSParser parser;
    };

    MarketFeed::MarketFeed(const io::IOContext& context, RestFetch fetch, Instruments& instruments, Currencies& currencies, ContractSizes& contract_sizes,
                           MarketFeedConfig config, MarketFeedCallbacks callbacks):
        _context(context),
        _instruments(instruments),
        _contract_sizes(contract_sizes),
        _config(std::move(config)),
        _callbacks(std::move(callbacks)),
        _loader(fetch, instruments, currencies, contract_sizes),
        _history(std::make_unique<details::HistoryLoader>(std::move(fetch), instruments, contract_sizes, [this] { return now(); })),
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
        _loader.load(_config.inst_types, [this](const std::expected<InstrumentLoadSummary, InstrumentLoadError>& outcome) {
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
            // Ready even when stopped meanwhile: the registries have the instruments.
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

    MarketFeed::Stream& MarketFeed::stream(const StreamKind kind) {
        auto& slot = _streams[static_cast<std::size_t>(kind)];
        if (!slot) {
            slot = std::make_unique<Stream>(*this, kind);
            if (_started && _ready) {
                slot->connection.start();
            }
        }
        return *slot;
    }

    bool MarketFeed::change(const std::string_view instrument_id, const std::string_view channel, const StreamKind kind, const bool subscribe) {
        const auto id = InstrumentId::from(instrument_id);
        const auto inst = id ? okx::inst_id(*id) : std::nullopt;
        if (!inst) {
            return false;
        }
        const std::string named = topic(channel, *inst);
        if (subscribe) {
            stream(kind).connection.subscribe(named);
        } else if (const auto& target = _streams[static_cast<std::size_t>(kind)]) {
            // A stream never made has nothing to unsubscribe from; making it would connect it.
            target->connection.unsubscribe(named);
        }
        return true;
    }

    bool MarketFeed::subscribe_quotes(const std::string_view instrument_id) {
        return change(instrument_id, QUOTES, StreamKind::Public, true);
    }

    bool MarketFeed::unsubscribe_quotes(const std::string_view instrument_id) {
        return change(instrument_id, QUOTES, StreamKind::Public, false);
    }

    bool MarketFeed::subscribe_trades(const std::string_view instrument_id) {
        return change(instrument_id, TRADES, StreamKind::Business, true);
    }

    bool MarketFeed::unsubscribe_trades(const std::string_view instrument_id) {
        return change(instrument_id, TRADES, StreamKind::Business, false);
    }

    std::optional<MarketFeed::CandleBars> MarketFeed::candle_bars(const std::string_view bar_type) {
        const BarType* type = nullptr;
        if (const auto known = _bar_type_by_key.find(std::string(bar_type)); known != _bar_type_by_key.end()) {
            type = known->second;
        } else {
            const auto parsed = BarType::from(bar_type);
            if (!parsed || parsed->source() != AggregationSource::External || !okx::inst_id(parsed->instrument_id()) || !candle_bar(parsed->spec())) {
                return std::nullopt;
            }
            type = &_bar_types.emplace_back(*parsed);
            _bar_type_by_key.emplace(std::string(bar_type), type);
        }
        return CandleBars{.type = type, .inst_id = *okx::inst_id(type->instrument_id()), .bar = *candle_bar(type->spec())};
    }

    bool MarketFeed::subscribe_bars(const std::string_view bar_type) {
        const auto bars = candle_bars(bar_type);
        if (!bars) {
            return false;
        }
        const std::string named = topic(candle_channel(bars->bar), bars->inst_id);
        ++_bars_by_topic[named][bars->type];
        stream(StreamKind::Business).connection.subscribe(named);
        return true;
    }

    bool MarketFeed::unsubscribe_bars(const std::string_view bar_type) {
        const auto known = _bar_type_by_key.find(std::string(bar_type));
        if (known == _bar_type_by_key.end()) {
            return false;
        }
        const BarType& type = *known->second;
        const std::string named = topic(candle_channel(*candle_bar(type.spec())), *okx::inst_id(type.instrument_id()));
        const auto by_topic = _bars_by_topic.find(named);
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
        _streams[static_cast<std::size_t>(StreamKind::Business)]->connection.unsubscribe(named);
        return true;
    }

    bool MarketFeed::request_bars(const std::string_view bar_type, const HistoryQuery query, HistoryDone<Bar> done) {
        const auto bars = candle_bars(bar_type);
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

        // The spec of `inst_id`; null if it is not loaded.
        const auto spec = [&](const std::string_view inst_id) -> const InstrumentSpec* {
            const auto id = instrument_id(inst_id);
            const Instrument* instrument = id ? _instruments.find(*id) : nullptr;
            return instrument ? &spec_of(*instrument) : nullptr;
        };

        if (const auto* event = std::get_if<api::Event>(&*message)) {
            if (!event->ok()) {
                ++_stats.rejected;
            }
        } else if (const auto* book = std::get_if<api::BookUpdate>(&*message)) {
            if (book->arg.channel != QUOTES) {
                return;
            }
            const InstrumentSpec* instrument = spec(book->arg.inst_id);
            for (const auto& top: book->data) {
                const auto quote = instrument ? details::to_quote(*instrument, _contract_sizes, book->arg.inst_id, top, now()) : std::nullopt;
                if (!quote) {
                    ++_stats.unconvertible;
                    continue;
                }
                ++_stats.quotes;
                if (_callbacks.on_quote) {
                    _callbacks.on_quote(*quote);
                }
            }
        } else if (const auto* trades = std::get_if<api::TradeUpdate>(&*message)) {
            const auto ts_init = now();
            for (const auto& trade: trades->data) {
                const InstrumentSpec* instrument = spec(trade.inst_id);
                const auto tick = instrument ? details::to_trade(*instrument, _contract_sizes, trade, ts_init) : std::nullopt;
                if (!tick) {
                    ++_stats.unconvertible;
                    continue;
                }
                ++_stats.trades;
                if (_callbacks.on_trade) {
                    _callbacks.on_trade(*tick);
                }
            }
        } else if (const auto* candles = std::get_if<api::CandleUpdate>(&*message)) {
            const auto subscribed = _bars_by_topic.find(topic(candle_channel(candles->bar), candles->arg.inst_id));
            if (subscribed == _bars_by_topic.end()) {
                return;
            }
            const InstrumentSpec* instrument = spec(candles->arg.inst_id);
            const auto ts_init = now();
            for (const auto& candle: candles->data) {
                if (!candle.confirm) {
                    continue; // still open: the bar is made when it closes
                }
                for (const auto& [type, count]: subscribed->second) {
                    const auto bar = instrument ? details::to_bar(*instrument, _contract_sizes, candles->arg.inst_id, *type, candle, type->spec().interval(), ts_init)
                                                : std::nullopt;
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
