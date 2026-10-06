#include "MarketFeed.h"

#include <random>
#include <utility>
#include <variant>

#include "common/StreamConnection.h"
#include "common/details/FeedDelivery.h"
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

        bool served(const BarType& type) noexcept {
            return inst_id(type.instrument_id()) && candle_bar(type.spec());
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
        _history(std::make_unique<details::HistoryLoader>(std::move(fetch), instruments, contract_sizes, _config.clock)),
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

    bool MarketFeed::change(const std::string_view instrument_id, const std::string_view channel, const StreamKind kind, const bool subscribe) {
        const auto id = InstrumentId::from(instrument_id);
        const auto inst = id ? okx::inst_id(*id) : std::nullopt;
        if (!inst) {
            return false;
        }
        const std::string named = topic(channel, *inst);
        if (subscribe) {
            stream(kind).connection.subscribe(named);
        } else if (Stream* target = _streams.find(static_cast<std::size_t>(kind))) {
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
        stream(StreamKind::Business).connection.subscribe(bars->topic);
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

        // The spec of `inst_id`; null if it is not loaded.
        const auto spec = [&](const std::string_view inst_id) -> const InstrumentSpec* {
            const auto id = instrument_id(inst_id);
            const Instrument* instrument = id ? _instruments.find(*id) : nullptr;
            return instrument ? &spec_of(*instrument) : nullptr;
        };
        const auto ts_init = adapter::now(_config.clock);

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
                const auto quote = instrument ? details::to_quote(*instrument, _contract_sizes, book->arg.inst_id, top, ts_init) : std::nullopt;
                adapter::details::deliver(quote, _callbacks.on_quote, _stats.quotes, _stats);
            }
        } else if (const auto* trades = std::get_if<api::TradeUpdate>(&*message)) {
            for (const auto& trade: trades->data) {
                const InstrumentSpec* instrument = spec(trade.inst_id);
                adapter::details::deliver(instrument ? details::to_trade(*instrument, _contract_sizes, trade, ts_init) : std::nullopt, _callbacks.on_trade,
                                          _stats.trades, _stats);
            }
        } else if (const auto* candles = std::get_if<api::CandleUpdate>(&*message)) {
            const auto* subscribed = _bars.subscribed(topic(candle_channel(candles->bar), candles->arg.inst_id));
            if (subscribed == nullptr) {
                return;
            }
            const InstrumentSpec* instrument = spec(candles->arg.inst_id);
            for (const auto& candle: candles->data) {
                if (!candle.confirm) {
                    continue; // still open: the bar is made when it closes
                }
                for (const auto& [type, count]: *subscribed) {
                    const auto bar = instrument ? details::to_bar(*instrument, _contract_sizes, candles->arg.inst_id, *type, candle, type->spec().interval(), ts_init)
                                                : std::nullopt;
                    adapter::details::deliver(bar, _callbacks.on_bar, _stats.bars, _stats);
                }
            }
        }
    }
}
