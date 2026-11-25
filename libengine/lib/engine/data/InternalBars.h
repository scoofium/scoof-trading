#pragma once

#include <chrono>
#include <cstddef>
#include <deque>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>

#include "engine/aggregator/BarAggregatorFactory.h"
#include "engine/data/DataClient.h"
#include "engine/data/DataEngine.h"
#include "engine/time/Clock.h"
#include "model/bar/Bar.h"
#include "model/bar/BarType.h"
#include "model/domain/Timestamp.h"
#include "model/tick/QuoteTick.h"
#include "model/tick/TradeTick.h"
#include "tools/TypePack.h"
#include "tools/str/CString.h"

namespace scoof {
    // The bus priority aggregations take ticks at: above IndicatorBinding's, so that a bar a tick
    // closes is out, and the indicators of it updated, before anything else sees the tick.
    inline constexpr int AGGREGATION_PRIORITY = 200;

    // The engine's own bars: it serves every bar type of AggregationSource::Internal, building its
    // bars from the trades of its instrument (bars of the last price) or its quotes (of the bid,
    // ask or mid), which it subscribes to through the engine, from the instrument's venue. Its
    // bars go through DataEngine::process(), so they are cached and published as a venue's are,
    // on "data.bars.<bar type>".
    //
    // Register it as a client: it claims the internal bar types, so subscriptions to them reach
    // it whatever venue they name. Subscriptions are counted by the engine; the first of a bar
    // type starts its aggregation, the last ends it. The aggregator is made at the first update,
    // at its precisions, those of the instrument.
    //
    // Time bars also close on `clock`'s time, `grace` after the end of their span, so that a
    // quiet market still gets its bars; a later update closes them at once, as ever. Their timers
    // run while the client is started.
    //
    // History of internal bars is not served yet: such requests are answered with nothing.
    //
    // `bus`, `clock` and the bar types it keeps must outlive the bars it makes, which refer to
    // their bar types: it keeps every bar type it served for as long as it lives.
    template<MarketData... Ts>
        requires one_of<Bar, Ts...>
    class InternalBars final: public DataClient<Ts...> {
        using Base = DataClient<Ts...>;

    public:
        using Engine = DataEngine<Ts...>;
        using DataType = scoof::DataType<Ts...>;

        // Its client id.
        static constexpr std::string_view ID = "INTERNAL";

        struct Options final {
            TimeBarOptions time{};
            // How long a time bar waits past the end of its span for late updates, before it
            // closes on the clock.
            std::chrono::milliseconds grace{0};
        };

        InternalBars(Engine& engine, typename Engine::Bus& bus, Clock& clock, const Options options = {}):
            Base(ID),
            _engine(engine),
            _bus(bus),
            _clock(clock),
            _options(options) {}

        [[nodiscard]]
        bool claims(const DataType type, const std::string_view key) const override {
            return type.template is<Bar>() && internal(key);
        }

        void start() override {
            _running = true;
            for (auto& [key, aggregation]: _aggregations) {
                arm(aggregation);
            }
        }

        void stop() override {
            _running = false;
            for (auto& [key, aggregation]: _aggregations) {
                aggregation.timer.cancel();
                aggregation.armed_for.reset();
            }
        }

        // The engine has forgotten every subscription, the underlying ones among them.
        void reset() override {
            _aggregations.clear();
        }

        void subscribe(const DataType type, const std::string_view key) override {
            if (!type.template is<Bar>() || !internal(key)) {
                return;
            }
            const BarType& bar_type = keep(key);
            const bool trades = bar_type.spec().price_type() == PriceType::Last;
            auto& aggregation = _aggregations.try_emplace(std::string(key)).first->second;
            aggregation.type = &bar_type;
            aggregation.source = trades ? DataType::template of<TradeTick>() : DataType::template of<QuoteTick>();

            const std::string_view instrument = bar_type.instrument_id().value();
            if (trades) {
                if constexpr (one_of<TradeTick, Ts...>) {
                    aggregation.feed = _bus.template subscribe<TradeTick>(Engine::template topic<TradeTick>(instrument),
                                                                          [this, &aggregation](const TradeTick& trade) { on_trade(aggregation, trade); }, AGGREGATION_PRIORITY);
                }
            } else {
                if constexpr (one_of<QuoteTick, Ts...>) {
                    aggregation.feed = _bus.template subscribe<QuoteTick>(Engine::template topic<QuoteTick>(instrument),
                                                                          [this, &aggregation](const QuoteTick& quote) { on_quote(aggregation, quote); }, AGGREGATION_PRIORITY);
                }
            }
            // An engine without the ticks' type can build nothing.
            aggregation.subscribed = aggregation.feed
                                     && _engine.execute(typename Engine::Subscribe{.type = aggregation.source,
                                                                                   .key = CString<>(instrument),
                                                                                   .venue = CString<>(bar_type.instrument_id().venue())})
                                            .has_value();
        }

        void unsubscribe(const DataType type, const std::string_view key) override {
            if (!type.template is<Bar>()) {
                return;
            }
            const auto it = _aggregations.find(std::string(key));
            if (it == _aggregations.end()) {
                return;
            }
            const Aggregation& aggregation = it->second;
            if (aggregation.subscribed) {
                const auto& id = aggregation.type->instrument_id();
                // Refused only when the ticks' client is gone, and their subscription with it.
                static_cast<void>(_engine.execute(typename Engine::Unsubscribe{.type = aggregation.source, .key = CString<>(id.value()), .venue = CString<>(id.venue())}));
            }
            _aggregations.erase(it);
        }

        void request(const DataRequestId id, const RequestData<Ts...>& /*request*/) override {
            this->handle_response(id, {});
        }

        // Bar types being built.
        [[nodiscard]]
        std::size_t aggregations() const noexcept {
            return _aggregations.size();
        }

    private:
        struct Aggregation final {
            const BarType* type = nullptr;
            DataType source = DataType::template of<Bar>(); // the ticks it is built of
            std::unique_ptr<BarAggregator> aggregator;       // made at the first update
            TimeBarAggregator* time = nullptr;               // the aggregator, if of a time bar
            typename Engine::Bus::Subscription feed;
            bool subscribed = false; // to the ticks, through the engine
            ClockTimer timer;
            std::optional<LocalTime> armed_for;
        };

        [[nodiscard]]
        static bool internal(const std::string_view key) {
            const auto parsed = BarType::from(key);
            return parsed && parsed->source() == AggregationSource::Internal;
        }

        // The bar type written `key`, kept for good.
        const BarType& keep(const std::string_view key) {
            const std::string name(key);
            if (const auto it = _types_by_key.find(name); it != _types_by_key.end()) {
                return *it->second;
            }
            const BarType& type = _types.emplace_back(*BarType::from(key));
            _types_by_key.emplace(name, &type);
            return type;
        }

        void on_trade(Aggregation& aggregation, const TradeTick& trade) {
            if (made(aggregation, trade.price().precision(), trade.size().precision())) {
                aggregation.aggregator->handle_trade(trade);
                arm(aggregation);
            }
        }

        void on_quote(Aggregation& aggregation, const QuoteTick& quote) {
            if (made(aggregation, quote.bid().precision(), quote.bid_size().precision())) {
                aggregation.aggregator->handle_quote(quote);
                arm(aggregation);
            }
        }

        // Makes the aggregator, at the precisions of its first update; whether there is one.
        bool made(Aggregation& aggregation, const FixedPrecision price_precision, const FixedPrecision size_precision) {
            if (!aggregation.aggregator) {
                aggregation.aggregator = make_bar_aggregator(*aggregation.type, price_precision, size_precision,
                                                             [this](const Bar& bar) { static_cast<void>(_engine.process(bar)); }, _options.time);
                if (aggregation.aggregator && aggregation.type->spec().is_time_aggregated()) {
                    aggregation.time = static_cast<TimeBarAggregator*>(aggregation.aggregator.get());
                }
            }
            return aggregation.aggregator != nullptr;
        }

        // Sets the timer of a time bar for the end of its open span, unless it is set for it.
        void arm(Aggregation& aggregation) {
            if (!_running || aggregation.time == nullptr) {
                return;
            }
            const auto end = aggregation.time->span_end();
            if (!end) {
                return;
            }
            // Armed on our clock for a span that ends by the venue's: `grace` allows for the gap.
            const LocalTime due = (*end + _options.grace).since_epoch();
            if (aggregation.armed_for == due) {
                return;
            }
            aggregation.armed_for = due;
            aggregation.timer = _clock.at(due, [this, &aggregation] {
                aggregation.armed_for.reset();
                aggregation.time->on_time(_clock.now());
                arm(aggregation); // for the next span
            });
        }

        Engine& _engine;
        typename Engine::Bus& _bus;
        Clock& _clock;
        Options _options;
        bool _running = false;

        // Every bar type served, kept for good, as the bars made of it refer to it.
        std::deque<BarType> _types;
        std::unordered_map<std::string, const BarType*> _types_by_key;
        // By bar type key.
        std::unordered_map<std::string, Aggregation> _aggregations;
    };
}
